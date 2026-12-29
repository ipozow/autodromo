# Running a league

Each host has its own drivers, standings, ghost library and matchmaking pool. The game ships with a loopback address and works offline. There is no shared public service preconfigured. A league can span multiple locations when its operator provides an HTTPS origin.

## Start on a Mac

The standalone kit targets Apple silicon. Use the same build as the players, a native arm64 Python 3.9+ and SQLite 3.25+ with window functions. No pip packages are required. Unzip the kit and run `Iniciar.command` in the extracted folder. You can also run `./Iniciar.command --port 8765` in Terminal. Keep that Terminal open. Control+C shuts down the host.

By default the kit stores results in `~/Library/Application Support/Autodromo-Liga/league.sqlite3`. Set `AUTODROMO_LEAGUE_DATA` to use another directory. The server runs on 127.0.0.1. That address always means the player's own device. For two different computers, configure the same HTTPS address on both.

To build from source, run these commands in the repository root.

```sh
cmake --preset compat
cmake --build --preset compat --target race_host
python3 tools/league_kit.py --build build/compat --output out/Autodromo-Liga.zip
python3 server/autodromo.py --library build/compat/librace_host.dylib
```

The development command writes to `build/league.sqlite3`. Stop the service before copying a database or upgrading. Preserve the directory, including any SQLite journal files. Active rooms exist only in memory. Keep each Python coordinator and its native library from the same package.

## Connect a pilot

In the garage go to **Carrera → En línea → Servidor**. Enter the operator's domain or full HTTPS origin. The editor accepts a port and refuses paths, query strings and embedded credentials. For testing on the same Mac, select **Servidor local**. A pilot can save an address before making any request. The command-line option `--server` overrides the profile preference until a server is explicitly saved in that session.

Each local profile receives a distinct identifier for each origin on first connection. Keep the local `league.sqlite3` with the player's other records. The secret in that file is the pilot's identity for the service. Deleting it loses access to that ranking. The host records an identifier derived from the secret. Public names may repeat. Use a display name suitable for other players to see. The server stores driver names, sporting ratings, results and submitted laps. Live commands and invitations are held in memory.

## Timed laps and ghosts

1. Choose the circuit, car, weather and assists. Record a clean lap in **Contrarreloj**. Previous records without replayable controls remain available locally.
2. Highlight **Clasificación** and use the arrows to switch between all-time and weekly tables. The weekly table uses the Monday 00:00 UTC boundary. Each class splits driving aids into assisted and unassisted groups.
3. **Publicar mi vuelta** sends your name and controls. The host simulates the run at 240 Hz and derives the lap time and downloadable ghost. Only the quickest valid lap for each table appears. A verified time can differ from a client display rounded to milliseconds.
4. **Elegir fantasma** scrolls between ranked laps, including adjacent pages of 20. Confirm to download and confirm again to drive. **Fantasma guardado** reuses the latest download for this pilot and category offline, even after changing servers. A downloaded target leaves personal bests and credits intact.

## One-lap racing

Choose **Duelo en vivo** and use left or right to select the format. The cars use stock equipment and automatic shifting. Both competitors share the circuit, model, surface and assist category.

- **Puntuable** enters the public queue. The search favours similar Elo and sportsmanship, then widens over 12 seconds. **Parrillas abiertas** shows a snapshot of other active queues. Select a category with the arrows and confirm to race under its conditions. The other pilot may have found a match by then.
- **Crear sala** opens a friendly race. Share the eight-digit code shown above the grid with the other pilot. Anyone with the code on this host can occupy the empty seat. The code expires once filled, closed or disconnected.
- **Con código** lets the guest check the car, track, assists and weather before joining. The guest can also paste a code split into two groups of four. Neither friendly result changes the public record. Ordinary time penalties still determine who wins.

A public driver starts with 1,200 Elo and 75/100 sportsmanship. Elo transfers only after 30 seconds of racing, both cars passing the 100 m marker and a decisive result. **Ranking de duelos** orders all rated drivers by Elo, including ties. A clean finish earns four conduct points. Track cuts, driving backwards, recoveries, avoidable rear impacts and withdrawals can reduce the score. Leaving after a match is made costs ten conduct points. Cancelling an unmatched search is free.

The server alone advances both cars. It expires stale controls after 0.6 seconds and adjudicates a disconnect after ten seconds. The client buffers snapshots for smooth playback. A race continues when the pause dialog is open. Use the post-race TV option to review it.

## Operator notes

Use a single coordinator process for a given database. Live rooms are local to that process. The development server has bounded room, connection, payload and simultaneous replay counts. Keep it on loopback behind an operator-managed HTTPS reverse proxy for access from another machine. Forward the `/v1/` routes with their query strings, authorization header and content length. Support the upload limit of 20,736,036 bytes and downloads up to 32 MiB. Disable caching and redact credentials, driver names and invitation paths from logs. Live clients exchange requests at up to 40 Hz per seat. Tune any proxy limits with this traffic in mind.

The included service is intended for a small managed league. Public operation also needs hosting, transport configuration, capacity tests, backups, account recovery, retention rules and moderation appropriate to the operator. No relay, cloud account, identity verification or automatic publication is included. Server validation checks simulated controls and sporting rules. It does not establish that a human supplied the inputs.

For a full loopback check, build all targets and run `ctest --preset compat -R network --output-on-failure` in the source checkout. The suite uses temporary databases and a random local port. Run the two-window simulation separately from GPU shader instrumentation.

To check both classified finishes over the real transport, run the optional real-time test on the same Mac.

```sh
python3 tests/league_tests.py build/compat/librace_host.dylib \
    build/compat/exchange_tests --client build/compat/network_tests --finish
```

Two independent game clients read the interpolated scene and steer around Bahía Clara using a look-ahead controller. They cannot set positions or times. The test waits for both chequered flags, checks that both clients received the same final tick and winner, then fetches both standings. A clean finish earns four sportsmanship points each and moves 16 Elo points from the slower pilot to the winner. The temporary league must record exactly one outcome and one transfer. This local test does not measure wide-area latency or server capacity.

Append `--jitter` to the command above to introduce 32–50 ms of additional round-trip time for each live sync, plus an extra 42 ms every 37th update per connection. The delays fall before and after the simulation lock. Both players must still finish without a penalty and neither interpolated tick counter may go backwards. This exercises uneven timing on loopback, with ordered delivery.

Use `--finish --pairs 4 --jitter` to run four overlapping duels on the same loopback host. Each pair has a separate directory. The test waits for both seats on one grid before joining the next. Every client checks standings after its own finish. When all races have ended, the test verifies one result and rating transfer per room, individual records, and tied positions on the shared ladder. The driver count belongs to distinct two-seat races. Up to eight pairs can be requested in this test.

Add `--reconnect` to that command to close the first join response and one racing response per driver after the server has accepted the request. Clients must resume in their own seats. The test still requires the same podium order, clean finishes, and one score transfer per room. The interruption occurs near the start, on a straight. This does not represent arbitrary packet loss in a corner or the ten-second disconnection timeout.
