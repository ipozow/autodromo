// A seat record is shared by the main and rear views. Each joint rotates
// about its actual parent. All animation is seekable, including the wave
// triggered as the featured car passes a row during a replay.
float2x2 fanTurn(float a) {
    float c=cos(a),s=sin(a);
    return float2x2(float2(c,-s),float2(s,c));
}
vertex Raster spectatorVertex(uint id [[vertex_id]],uint index [[instance_id]],
                              device const Vertex* vertices [[buffer(0)]],
                              constant FrameData& frame [[buffer(1)]],
                              device const Spectator* seats [[buffer(3)]]) {
    Vertex v=vertices[id];
    Spectator fan=seats[index];
    float3 local=v.position,n=v.normal;
    float phase=fan.facing.z,time=frame.eyeTime.w;
    float amount=abs(fan.facing.w);
    uint stance=fan.palette[1]>>24, style=fan.palette[2]>>24;
    uint pattern=fan.palette[3]>>24, joint=uint(v.uv.y);
    float angle=float(fan.palette[0]>>24)*(1.f/255.f);
    float3 forward=float3(fan.facing.x,0,fan.facing.y);
    float3 right=float3(forward.z,0,-forward.x);
    float3x3 basis=float3x3(right,float3(0,1,0),forward);
    float3 delta=frame.vehicle.xyz-fan.seat.xyz;
    float along=dot(delta,right);
    float passing=1.f-smoothstep(24.f,89.f,abs(along)+5.f*sin(phase));
    float rise=stance==2?saturate(.85f*passing+.15f*sin(phase+time*1.4f)+.18f):0.f;
    float3 albedo=unpackColor(fan.palette[v.rgb]);
    if(joint==FanHead || joint==FanCap || joint==FanShades) {
        if(joint==FanCap && fan.facing.w<0) local.z-=.122f;
        if(joint==FanShades) {
            if(!(style&1)) local.z-=.1f;
            albedo=float3(.012f,.022f,.034f);
        }
        float yaw=clamp(along*.023f,-.64f,.64f)*passing+.082f*cos(phase+time*1.6f);
        float2x2 turn=fanTurn(yaw);
        local.xz=turn*(local.xz-float2(0,.086f))+float2(0,.086f);
        n.xz=turn*n.xz;
        local.z+=sin(phase+time*(1.3f+amount))*.014f;
    }
    if(joint==FanMark || joint==FanScarf) {
        albedo=dot(albedo,float3(.21f,.72f,.07f))>.49f?float3(.023f,.036f,.075f):float3(.9f,.85f,.77f);
        if(joint==FanScarf && !(style&2)) local.xz*=.51f;
        if(joint==FanMark && !pattern) local.z-=.055f;
    }
    if(joint==FanSleeve || joint==FanWrist) {
        // A pair of clapping hands, a single waving arm, or a two-arm salute.
        float side=sign(local.x);
        float wave=sin(time*(4.8f+angle)+phase+side*.88f);
        bool cheering=stance==2 || (stance==1 && side>0);
        float salute=cheering?passing*(.91f+.09f*wave):0.f;
        float clap=amount*(.5f+.5f*sin(phase+time*10.f))*(1.f-salute);
        float2 elbow=float2(.205f,.129f), shoulder=float2(.46f,.065f);
        float2x2 upper=fanTurn(mix(.37f*amount,2.63f,salute));
        if(joint==FanWrist) {
            float2x2 lower=fanTurn(mix(amount*(1.02f+.19f*wave),1.42f+.17f*wave,salute));
            local.yz=shoulder+upper*(elbow-shoulder)+lower*(local.yz-elbow);
            n.yz=lower*n.yz;
            float2x2 spread=fanTurn(-side*.25f*clap+wave*.22f*salute);
            float2 pivot=float2(side*.22f,shoulder.x+(upper*(elbow-shoulder)).x);
            local.xy=pivot+spread*(local.xy-pivot);
            n.xy=spread*n.xy;
        } else {
            local.yz=shoulder+upper*(local.yz-shoulder);
            n.yz=upper*n.yz;
            if(v.rgb==1 && pattern==4) albedo=unpackColor(fan.palette[0]);
        }
    }
    if(joint!=FanLower) {
        float2 knee=float2(.068f,.38f);
        float2x2 stand=fanTurn(-1.36f*rise);
        if(joint==FanThigh) {
            local.yz=knee+stand*(local.yz-knee);
            n.yz=stand*n.yz;
        } else {
            float2x2 lean=fanTurn(.084f-.16f*angle+.034f*cos(phase+time*1.8f));
            local.yz=lean*local.yz+knee-stand*knee;
            n.yz=lean*n.yz;
        }
    }
    local.x*=.86f+.24f*angle;
    float4 world=float4(fan.seat.xyz+basis*(local*fan.seat.w),1.f);
    float shade=.72f-.52f*saturate(1.53f*local.y);
    Raster result={frame.vp*world,world.xyz,basis*n,float2(0),float2(0),half4(half3(albedo),half(shade)),Matte};
    result.openings=half3(.013h,.011h,.009h);
    if(writesMotion) result.opened=frame.shutterOpen[Static]*world;
    return result;
}
