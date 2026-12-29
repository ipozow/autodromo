"""Matchmaking and wall-clock integration for two-seat races."""

import base64
import secrets
from dataclasses import dataclass
from engine import Race, HZ, DEAD_PEDALS

COUNTDOWN = 4
DISCONNECT = 10
READY = 2.5  # accept recovery for longer than we advertise an open grid
RESULT_TTL = 60
MAX_ROOMS = 48


class Reject(Exception):
    def __init__(self, status):
        self.status = status


@dataclass
class Seat:
    driver: str
    name: str
    last: float
    entered: float
    skill: int
    rating: int
    command: tuple = DEAD_PEDALS
    sequence: int = -1


class Room:
    def __init__(self, engine, key, first, invite=None):
        self.id = secrets.token_hex(12)
        self.key = key
        self.invite = invite
        self.game = Race(engine, key)
        self.seats = [first]
        self.start = None
        self.ended = None
        self.delta = 0
        self.redirect = None

    def side(self, driver):
        for i, seat in enumerate(self.seats):
            if seat.driver == driver:
                return i
        raise Reject(404)

    def snapshot(self, now, standings, side):
        mine = self.seats[side]
        both = len(self.seats) == 2
        info = dict(room=self.id, seat=side, sequence=mine.sequence,
                    opponent=self.seats[1-side].name if both else "",
                    opponent_skill=self.seats[1-side].skill if both else 0,
                    change=-self.delta if side else self.delta,
                    eligible=0 if self.invite else self.game.summary[5],
                    countdown=max(0., self.start - now) if both else 0.,
                    packet=base64.b64encode(self.game.packet).decode("ascii"))
        if self.invite:
            info["invite"] = self.invite
        if mine.sequence < 1 or self.ended is not None:
            info.update(standings.stats(mine.driver))
        return info

    def update(self, now, standings):
        if self.ended is not None:
            return now - self.ended < RESULT_TTL
        if self.start is None:
            return now - self.seats[0].last < DISCONNECT
        # Never apply fresh inputs to time that has already elapsed.
        if now > self.start:
            tick = self.game.summary[0]
            goal = min(int((now - self.start) * HZ), tick + HZ * DISCONNECT)
            while goal > tick and not self.game.summary[1]:
                # A lost packet must not hold an accelerator indefinitely.
                cmd = [p.command if self.start + tick / HZ - p.last < .60 else DEAD_PEDALS
                       for p in self.seats]
                count = min(goal - tick, HZ // 10)
                self.game.advance(count, *cmd)
                tick += count
        expired = sum(1 << i for i, p in enumerate(self.seats) if now - p.last >= DISCONNECT)
        if expired:
            self.game.disconnect(expired)
        if self.game.summary[1]:
            _, _, winner, a, b, eligible = self.game.summary
            if not self.invite:
                self.delta = standings.score(self.id, [s.driver for s in self.seats], winner, (a, b),
                                             ranked=eligible)
            self.ended = now
        return True


class Grid:
    def __init__(self, engine, standings):
        self.engine = engine
        self.standings = standings
        self.rooms = {}
        self.redirects = {}
        self.invitations = {}

    def remove(self, room):
        self.rooms.pop(room.id)
        if room.redirect:
            self.redirects.pop(room.redirect, None)
        if room.invite:
            self.invitations.pop(room.invite, None)
        room.game.close()

    def close(self):
        for room in list(self.rooms.values()):
            self.remove(room)

    @staticmethod
    def affinity(first, second, now):
        # Prefer close matches, then widen as the oldest pilot waits.
        # Never mix cars, circuits, weather or assisted categories.
        age = max(0., now - min(first.entered, second.entered))
        strength = abs(first.skill - second.skill)
        conduct = abs(first.rating - second.rating)
        if age < 12 and (strength > 160 + 60 * age or conduct > 14 + 4 * age):
            return None
        return strength + 11 * conduct - 4 * min(age, 60.)

    def openings(self, driver, now):
        """One anonymous entry per category, ordered for this driver."""
        stats = self.standings.stats(driver)
        user = Seat(driver, "", now, now, stats["skill"], stats["rating"])
        candidates = {}
        for room in self.rooms.values():
            if room.invite or room.start is not None:
                continue
            pilot = room.seats[0]
            if pilot.driver == driver or now - pilot.last > READY:
                continue
            distance = self.affinity(pilot, user, now)
            queue = candidates.setdefault(room.key, [0, 0, float("inf")])
            queue[0] += 1
            if distance is not None:
                queue[1] += 1
                queue[2] = min(distance, queue[2])
        order = sorted(candidates.items(), key=lambda item: (item[1][2], -item[1][0], item[0]))
        return [dict(category=list(key), waiting=count, compatible=eligible)
                for key, (count, eligible, _) in order]

    def candidate(self, key, entrant, now):
        if now - entrant.last > READY:
            return None
        choices = []
        for room in self.rooms.values():
            if room.invite or room.key != key or room.start is not None:
                continue
            pilot = room.seats[0]
            if pilot.driver == entrant.driver or now - pilot.last > READY:
                continue
            distance = self.affinity(pilot, entrant, now)
            if distance is not None:
                choices.append((distance, pilot.entered, room))
        return min(choices, key=lambda item: item[:2])[2] if choices else None

    def refresh(self, now):
        for room in list(self.rooms.values()):
            if not room.update(now, self.standings):
                self.remove(room)
        # Two pilots can become compatible while both are waiting. Keep
        # their original room handles usable until the result expires.
        for room in list(self.rooms.values()):
            if room.invite or room.id not in self.rooms or room.start is not None:
                continue
            other = self.candidate(room.key, room.seats[0], now)
            if other:
                room.seats.append(other.seats[0])
                room.start = now + COUNTDOWN
                room.redirect = other.id
                self.redirects[other.id] = room.id
                self.remove(other)

    def invited(self, code, driver, now):
        room = self.invitations.get(code)
        if not room or room.start is not None or now - room.seats[0].last > READY:
            raise Reject(410)
        if room.seats[0].driver == driver:
            raise Reject(409)
        return room

    def join(self, driver, name, key, now, invite=None):
        self.refresh(now)
        for room in self.rooms.values():
            if room.ended is not None:
                continue
            if any(s.driver == driver for s in room.seats):
                # A lost join reply may be retried with the same identity.
                # A public join must not resume a private session or vice versa.
                i = room.side(driver)
                intended = "new" if room.invite and not i else room.invite
                if room.key != key or intended != invite:
                    raise Reject(409)
                room.seats[i].last = now
                return room.snapshot(now, self.standings, i)
        if not invite:
            self.standings.register(driver, name)
        stats = self.standings.stats(driver)
        seat = Seat(driver, name, now, now, stats["skill"], stats["rating"])
        if not invite:
            waiting = self.candidate(key, seat, now)
        elif invite == "new":
            waiting = None
            invite = f"{secrets.randbelow(100000000):08d}"
            while invite in self.invitations:
                invite = f"{secrets.randbelow(100000000):08d}"
        else:
            waiting = self.invited(invite, driver, now)
            if waiting.key != key:
                raise Reject(410)
        if waiting:
            waiting.seats.append(seat)
            waiting.start = now + COUNTDOWN
            return waiting.snapshot(now, self.standings, 1)
        if len(self.rooms) >= MAX_ROOMS:
            raise Reject(503)
        room = Room(self.engine, key, seat, invite)
        self.rooms[room.id] = room
        if invite:
            self.invitations[invite] = room
        return room.snapshot(now, self.standings, 0)

    def sync(self, driver, code, now, sequence=None, command=None):
        room = self.rooms.get(self.redirects.get(code, code))
        if not room:
            raise Reject(404)
        side = room.side(driver)
        if not room.update(now, self.standings):
            self.remove(room)
            raise Reject(404)
        if sequence is None:
            if room.start is None:
                self.remove(room)
                return {"left": True}
            room.game.withdraw(side)
            room.update(now, self.standings)
        else:
            seat = room.seats[side]
            if sequence > seat.sequence:
                seat.command = command
                seat.last = now
                seat.sequence = sequence
        return room.snapshot(now, self.standings, side)
