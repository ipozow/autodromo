#include "Metrics.hpp"
#include "sim/Vehicle.hpp"
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <cstdio>
#include <fstream>
#include <numeric>
#include <stdexcept>

namespace autodromo {
// GPUStartTime / GPUEndTime use the host uptime clock. Convert ticks
// explicitly so these diagnostics do not depend on steady_clock's epoch.
double uptime() {
    static const double seconds=[] {
        mach_timebase_info_data_t tb{};
        mach_timebase_info(&tb);
        return 1.e-9*tb.numer/tb.denom;
    }();
    return double(mach_absolute_time())*seconds;
}
double memoryMiB() {
    task_vm_info_data_t info{};
    mach_msg_type_number_t count=TASK_VM_INFO_COUNT;
    auto status=task_info(mach_task_self(),TASK_VM_INFO,reinterpret_cast<task_info_t>(&info),&count);
    return status==KERN_SUCCESS ? double(info.phys_footprint)/1048576. : -1.;
}
const char* thermalName(unsigned state) {
    constexpr const char* names[]={"NOMINAL","MODERADA","ALTA","CRITICA"};
    return state<4 ? names[state] : "N/D";
}
void Sample::setWheelState(const Pose& p) {
    peakDeltaV=p.strike.peakDeltaV;
    fuel=p.fuelL;
    flow=p.litresPerHour;
    clutch=p.clutch;
    grime=p.dirt;
    tumbling=p.tumble.active;
    for(unsigned i=0;i<p.wheels.size();++i) {
        const auto& w=p.wheels[i];
        wheelLoad[i]=w.load;
        wheelTravel[i]=w.compression;
        tireC[i]=w.tireC;
        brakeC[i]=w.brakeC;
        deflation[i]=w.deflation;
        pickup[i]=w.pickup;
        wear[i]=w.wear;
        kPa[i]=w.kPa;
        friction[i]=w.friction;
        swept[i]=w.swept;
    }
}
void Cadence::add(double ms) {
    if(!(ms>0 && std::isfinite(ms))) return;
    overBudget-=intervals[cursor]>budget;
    lastMs=intervals[cursor]=float(ms);
    overBudget+=lastMs>budget;
    cursor=(cursor+1)%window;
    n=std::min(window,n+1);
    auto sorted=intervals;
    std::sort(sorted.begin(),sorted.begin()+n);
    p95=sorted[(95*n-1)/100]; p99=sorted[(99*n-1)/100];
    worstMs=sorted[n-1];
    double sum=std::accumulate(sorted.begin(),sorted.begin()+n,0.);
    fps=float(n*1000./sum);
}
void Metrics::record(std::size_t entries) {
    log.reserve(entries);
    limit=entries;
}
void Metrics::push(Sample s) {
    latest=s;
    if(log.size()<limit) log.push_back(s);
    submitted.add(s.frameMs);
}
void Metrics::writeCSV(const char* path,std::span<const double> serial,std::span<const FrameRelease> paced) const {
    if(!paced.empty() && (!serial.empty() || paced.size()!=log.size()))
        throw std::invalid_argument("Cronología de GPU incompatible");
    if(!serial.empty() && serial.size()!=log.size())
        throw std::invalid_argument("Faltan muestras de tiempo de fotograma");
    std::ofstream out(path);
    const bool profile=!log.empty() && log.front().frequency;
    out<<"frame,interval_ms,encode_cpu_ms,physics_ms,physics_steps,gpu_ms,footprint_mib,draw_calls,"
         "triangles_all,triangles_main,visible_batches,internal_w,internal_h,output_w,output_h,metal4fx,"
         "thermal,presented_time_s,display_interval_ms,target_time_s,slot_wait_ms,metal_allocated_mib,"
         "simulation_s,station_m,offset_m,kmh,rpm,steer_rad,throttle,brake,slip,gear,camera,msaa,motion_blur,"
         "paused,longitudinal_g,lateral_g,slip_ratio_rl,slip_ratio_rr,callback_time_s,"
         "load_fl_n,load_fr_n,load_rl_n,load_rr_n,travel_fl_m,travel_fr_m,travel_rl_m,travel_rr_m,"
         "heave_m,pitch_rad,roll_rad,circuit,length_m,half_width_m,road_height_m,road_pitch_rad,road_roll_rad,"
         "trial_phase,lap,sector,elapsed_s,last_s,best_s,reference_s,delta_s,sector1_s,sector2_s,sector3_s,"
         "turn,turn_s,turn_delta_s,ghost_mode,ghost_active,ghost_m,ghost_draw,ghost_mirror,wrong_way,bloom,"
         "review_turn,sheet,completed,still,review_s,review_delta_s,inset_turn,inset_s,inset_ghost,light,preferred_latency,"
         "world_draws,mirror_batches,inset_batches,wire_batches,"
         "race_phase,race_position,race_laps,difficulty,rivals_main,rivals_rear,rivals_shadow,rival_triangles,"
         "car,mixed_grid,full_grid,rivals_reflected,spectators_main,spectator_triangles,"
         "weather,aids,interventions,damage_front,damage_rear,damage_left,damage_right,damage_drive,"
         "damage_fl,damage_fr,damage_rl,damage_rr,battery_fraction,power_kw,yaw_rate_rad_s,sideslip_rad,"
         "impact,retired,tire_fl_c,tire_fr_c,tire_rl_c,tire_rr_c,brake_fl_c,brake_fr_c,brake_rl_c,brake_rr_c,"
         "deflation_fl,deflation_fr,deflation_rl,deflation_rr,peak_delta_v_m_s,mirror_views,"
         "race_crossing_s,penalty_s,track_cuts,classification_pending,pickup_fl,pickup_fr,pickup_rl,pickup_rr,"
         "wear_fl,wear_fr,wear_rl,wear_rr,kpa_fl,kpa_fr,kpa_rl,kpa_rr,fuel_l,litres_hour,clutch,grime,tumbling,"
         "dynamic_weather,rain,water_film,cloud_cover,race_grid,qualifying_s,yellow,local_yellow,"
         "pit_request,pit_service,pit_remaining_s,pit_stops,sporting_penalty_s,"
         "mu_fl,mu_fr,mu_rl,mu_rr,compound,pit_compound,range_m,energy_per_lap,goal_m,forecast_film,incidents,depleted,"
         "swept_fl,swept_fr,swept_rl,swept_rr";
    const bool timeline=(!serial.empty() || !paced.empty()) && log.front().timeline;
    if(timeline) out<<",prepare_ms,record_ms,commit_ms,thread_ms,physics_thread_ms,queued_ms";
    if(timeline && !serial.empty()) out<<",notify_ms,resume_ms";
    if(!serial.empty()) out<<",serial_ms";
    if(!paced.empty()) out<<",wake_ms,ready_ms";
    if(profile) out<<",gpu_hz,visibility_ms,probe_ms,shadow_ms,wet_ms,mirror_ms,inset_ms,world_ms,bloom_ms,composite_ms";
    out<<'\n';
    out.precision(15);
    size_t sampleIndex=0;
    for(auto& s:log) {
        out<<s.id<<','<<s.frameMs<<','<<s.cpuMs<<','<<s.physicsMs<<','<<s.stepCount<<','
        <<s.gpuMs<<','<<s.footprintMiB<<','<<s.draws<<','<<s.triangles<<','<<s.mainTriangles
        <<','<<s.visibleBatches<<','<<s.width<<','<<s.height<<','<<s.outputWidth<<','<<s.outputHeight
        <<','<<s.metalFX<<','<<thermalName(s.thermal)<<','<<s.presentTime<<','<<s.presentMs
        <<','<<s.targetTime<<','<<s.slotWaitMs<<','<<s.gpuMiB<<','<<s.simTime<<','<<s.station<<','<<s.offset
        <<','<<s.kmh<<','<<s.rpm<<','<<s.steer<<','<<s.throttle<<','<<s.brake<<','<<s.slip<<','<<s.gear
        <<','<<s.camera<<','<<s.msaa<<','<<s.motion<<','<<s.paused<<','<<s.longG<<','<<s.latG
        <<','<<s.slipRearLeft<<','<<s.slipRearRight<<','<<s.callbackTime;
        for(float load:s.wheelLoad) out<<','<<load;
        for(float travel:s.wheelTravel) out<<','<<travel;
        out<<','<<s.heave<<','<<s.pitch<<','<<s.roll<<','<<s.circuit<<','<<s.length<<','<<s.halfWidth
           <<','<<s.roadHeight<<','<<s.roadPitch<<','<<s.roadRoll<<','<<s.phase<<','<<s.lap<<','<<s.sector
           <<','<<s.elapsed<<','<<s.lastLap<<','<<s.bestLap<<','<<s.reference<<','<<s.delta;
        for(double split:s.sectors) out<<','<<split;
        out<<','<<s.corner<<','<<s.cornerTime<<','<<s.cornerDelta<<','<<s.ghostMode<<','<<s.hasGhost
           <<','<<s.ghostStation<<','<<s.ghostDraw<<','<<s.ghostMirror<<','<<s.wrongWay<<','<<s.bloom
           <<','<<s.reviewTurn<<','<<s.sheet<<','<<s.completed<<','<<s.still
           <<','<<s.reviewTime<<','<<s.reviewDelta<<','<<s.insetTurn<<','<<s.insetTime<<','<<s.insetGhost<<','<<s.light<<','<<s.latency
           <<','<<s.worldDraws<<','<<s.rearBatches<<','<<s.insetBatches<<','<<s.wireBatches
           <<','<<s.racePhase<<','<<s.racePosition<<','<<s.raceLaps<<','<<s.difficulty
           <<','<<s.rivalsMain<<','<<s.rivalsRear<<','<<s.rivalsShadow<<','<<s.rivalTriangles
           <<','<<s.car<<','<<s.mixedGrid<<','<<s.fullGrid<<','<<s.rivalsReflected
           <<','<<s.spectators<<','<<s.crowdTriangles
           <<','<<s.weather<<','<<s.aids<<','<<s.interventions;
        for(float value:s.damage) out<<','<<value;
        for(float value:s.tireDamage) out<<','<<value;
        out<<','<<s.battery<<','<<s.powerKW<<','<<s.yawRate<<','<<s.sideslip<<','<<s.impact<<','<<s.retired;
        for(float value:s.tireC) out<<','<<value;
        for(float value:s.brakeC) out<<','<<value;
        for(float value:s.deflation) out<<','<<value;
        out<<','<<s.peakDeltaV<<','<<s.mirrorViews<<','<<s.raceCrossing<<','<<s.penalty
           <<','<<s.trackCuts<<','<<s.classificationPending;
        for(float value:s.pickup) out<<','<<value;
        for(float value:s.wear) out<<','<<value;
        for(float value:s.kPa) out<<','<<value;
        out<<','<<s.fuel<<','<<s.flow<<','<<s.clutch<<','<<s.grime<<','<<s.tumbling
           <<','<<s.dynamic<<','<<s.rain<<','<<s.waterFilm<<','<<s.cloudCover<<','<<s.grid
           <<','<<s.qualifying<<','<<s.yellow<<','<<s.localYellow<<','<<s.pitRequest
           <<','<<s.pitService<<','<<s.pitLeft<<','<<s.stops<<','<<s.sporting;
        for(float value:s.friction) out<<','<<value;
        out<<','<<s.compound<<','<<s.pitCompound<<','<<s.range<<','<<s.energyPerLap
           <<','<<s.goalMetres<<','<<s.forecastFilm<<','<<s.incidents<<','<<s.depleted;
        for(float value:s.swept) out<<','<<value;
        if(timeline) out<<','<<s.prepareMs<<','<<s.recordMs<<','<<s.commitMs<<','<<s.threadMs<<','<<s.physicsThreadMs
                        <<','<<s.queuedMs;
        if(timeline && !serial.empty()) out<<','<<s.notifyMs<<','<<s.resumeMs;
        if(!serial.empty()) out<<','<<serial[sampleIndex++];
        if(!paced.empty()) {
            const auto& frame=paced[sampleIndex++];
            out<<','<<(frame.woke-frame.scheduled)*1000.<<','<<(s.gpuEnd-frame.scheduled)*1000.;
        }
        if(profile) {
            out<<','<<s.frequency;
            for(auto stage:s.stages) out<<','<<stage;
        }
        out<<'\n';
    }
    out.close();
    if(!out) throw std::runtime_error("No se pudo guardar el archivo de telemetría");
}
void Metrics::summary(unsigned warmup) const {
    if(log.size()<=warmup) return;
    std::printf("Samples %zu | warmup %u\n",log.size()-warmup,warmup);
    for(auto [name,field]:{std::pair{"interval",&Sample::frameMs},{"cpu encode",&Sample::cpuMs},
                            {"physics",&Sample::physicsMs},{"gpu",&Sample::gpuMs},{"display",&Sample::presentMs}}) {
        std::vector<double> valid;
        for(std::size_t i=warmup;i<log.size();++i) {
            double d=log[i].*field;
            if(d>=0 && (d>0 || field==&Sample::physicsMs)) valid.push_back(d);
        }
        if(valid.empty()) { std::printf("%s N/A\n",name); continue; }
        std::sort(valid.begin(),valid.end());
        double mean=std::accumulate(valid.begin(),valid.end(),0.)/valid.size();
        auto pct=[&](int p){return valid[(valid.size()*p-1)/100];};
        std::printf("%s ms | mean %.3f p50 %.3f p95 %.3f p99 %.3f | n=%zu\n",name,mean,pct(50),pct(95),pct(99),valid.size());
        if(field==&Sample::presentMs) {
            auto late=std::count_if(valid.begin(),valid.end(),[](double ms){return ms>20.;});
            std::printf("Presented cadence | %.2f FPS | intervals >20 ms: %zu\n",1000/mean,std::size_t(late));
        }
    }
    std::printf("Last | %u x %u -> %u x %u | %u draws, %u main tris, %u all | %.1f MiB | %s\n",
                latest.width,latest.height,latest.outputWidth,latest.outputHeight,latest.draws,
                latest.mainTriangles,latest.triangles,latest.footprintMiB,thermalName(latest.thermal));
}
}
