#pragma once
#include "FirstPersonBodyIK.h"
#include <array>
#include <cstdint>

namespace tr::firstperson::roomscale {
inline Vec Horizontal(Vec v) {return {v.x,0,v.z};}
inline float Angle(float a) {return std::remainder(a,6.28318530718f);}
struct Pose {
    Vec eye{},point[3]{};
    Basis orientation[3]{};
    bool oriented=false;
    float headYaw=0;
    double time=0;
};
struct RigidMotion {
    Basis rotation=IdentityBasis();Vec before{},after{};
    float error=0,angle=0,yaw=0;
    Vec Apply(Vec p) const {return Add(after,Transform(rotation,Sub(p,before)));}
};

// One least-squares rigid fit owns the motion evidence. Device positions and
// orientation axes contribute to the same covariance, rather than independent
// detectors subsequently overriding one another's decisions.
inline RigidMotion Fit(const Pose& a,const Pose& b) {
    RigidMotion result;
    for(int i=0;i<3;++i) {
        result.before=Add(result.before,Scale(a.point[i],1.f/3));
        result.after=Add(result.after,Scale(b.point[i],1.f/3));
    }
    double s[3][3]{};
    for(int device=0;device<3;++device) {
        const Vec av=Sub(a.point[device],result.before),bv=Sub(b.point[device],result.after);
        const float ap[]={av.x,av.y,av.z},bp[]={bv.x,bv.y,bv.z};
        for(int i=0;i<3;++i) for(int j=0;j<3;++j) s[i][j]+=ap[i]*bp[j];
        if(a.oriented && b.oriented) {
            // The head can look independently. The positional triangle is
            // authoritative; the axes only regularize otherwise weak fits.
            const double lever=device==0 ? .04 : .08;
            for(int i=0;i<3;++i) for(int j=0;j<3;++j) for(int k=0;k<3;++k)
                s[i][j]+=lever*lever*(i==2?-1:1)*(j==2?-1:1)*
                    a.orientation[device].r[i][k]*b.orientation[device].r[j][k];
        }
    }
    // Horn's symmetric quaternion matrix. Jacobi diagonalization avoids the
    // sign/eigenvalue ambiguity of an unshifted power iteration.
    const double trace=s[0][0]+s[1][1]+s[2][2];
    double n[4][4]={
        {trace,s[1][2]-s[2][1],s[2][0]-s[0][2],s[0][1]-s[1][0]},
        {s[1][2]-s[2][1],s[0][0]-s[1][1]-s[2][2],s[0][1]+s[1][0],s[2][0]+s[0][2]},
        {s[2][0]-s[0][2],s[0][1]+s[1][0],-s[0][0]+s[1][1]-s[2][2],s[1][2]+s[2][1]},
        {s[0][1]-s[1][0],s[2][0]+s[0][2],s[1][2]+s[2][1],-s[0][0]-s[1][1]+s[2][2]}};
    double v[4][4]{};for(int i=0;i<4;++i)v[i][i]=1;
    for(int iteration=0;iteration<32;++iteration) {
        int p=0,q=1;double maximum=0;
        for(int i=0;i<4;++i)for(int j=i+1;j<4;++j)
            if(std::fabs(n[i][j])>maximum){maximum=std::fabs(n[i][j]);p=i;q=j;}
        if(maximum<1.e-11)break;
        const double theta=(n[q][q]-n[p][p])/(2*n[p][q]);
        const double t=(theta>=0?1.:-1.)/(std::fabs(theta)+std::sqrt(1+theta*theta));
        const double c=1/std::sqrt(1+t*t),sn=t*c,off=n[p][q];
        n[p][p]-=t*off;n[q][q]+=t*off;n[p][q]=n[q][p]=0;
        for(int k=0;k<4;++k) {
            if(k!=p && k!=q) {
                const double ap=n[k][p],aq=n[k][q];
                n[k][p]=n[p][k]=c*ap-sn*aq;n[k][q]=n[q][k]=sn*ap+c*aq;
            }
            const double vp=v[k][p],vq=v[k][q];v[k][p]=c*vp-sn*vq;v[k][q]=sn*vp+c*vq;
        }
    }
    int largest=0;for(int i=1;i<4;++i)if(n[i][i]>n[largest][largest])largest=i;
    double w=v[0][largest],x=v[1][largest],y=v[2][largest],z=v[3][largest];
    if(w<0){w=-w;x=-x;y=-y;z=-z;}
    result.rotation={{{float(1-2*(y*y+z*z)),float(2*(x*y-z*w)),float(2*(x*z+y*w))},
                      {float(2*(x*y+z*w)),float(1-2*(x*x+z*z)),float(2*(y*z-x*w))},
                      {float(2*(x*z-y*w)),float(2*(y*z+x*w)),float(1-2*(x*x+y*y))}}};
    result.angle=float(2*std::atan2(std::sqrt(x*x+y*y+z*z),w));
    result.yaw=std::atan2(result.rotation.r[0][2]-result.rotation.r[2][0],
                          result.rotation.r[0][0]+result.rotation.r[2][2]);
    for(int i=0;i<3;++i){const Vec d=Sub(result.Apply(a.point[i]),b.point[i]);result.error+=Dot(d,d)/3;}
    result.error=std::sqrt(result.error);return result;
}


// Fit a single stationary pivot to the measured change of EACH tracked pose.
// Device orientation participates directly: equal position deltas alone are
// insufficient evidence of walking when the upper body rocks over planted feet.
struct PivotFit {Vec relative{};float error=0,travel=0;bool valid=false;};
struct PivotSolver {
    double normal[3][3]{},rhs[3]{},squaredTarget=0,squaredTravel=0;
    int observations=0;
    void AddPose(const Pose& before,const Pose& after) {
        if(!before.oriented || !after.oriented)return;
        for(int device=0;device<3;++device) {
            Basis rotation{};
            for(int i=0;i<3;++i)for(int j=0;j<3;++j)for(int k=0;k<3;++k)
                rotation.r[i][j]+=after.orientation[device].r[i][k]*before.orientation[device].r[j][k]*(i==2?-1.f:1.f)*(j==2?-1.f:1.f);
            const Vec p=device?before.point[device]:before.eye,q=device?after.point[device]:after.eye;
            const Vec target=Sub(Sub(q,before.eye),Transform(rotation,Sub(p,before.eye)));
            const float v[]={target.x,target.y,target.z};double axes[3][3]{};
            const Vec delta=Horizontal(Sub(q,p));squaredTravel+=Dot(delta,delta);
            squaredTarget+=Dot(target,target);++observations;
            for(int i=0;i<3;++i)for(int j=0;j<3;++j)axes[i][j]=(i==j?1.:0.)-rotation.r[i][j];
            for(int i=0;i<3;++i)for(int k=0;k<3;++k) {
                rhs[i]+=axes[k][i]*v[k];
                for(int j=0;j<3;++j)normal[i][j]+=axes[k][i]*axes[k][j];
            }
        }
    }
    PivotFit Solve() const {
        PivotFit result;if(!observations)return result;
        double system[3][4]{};
        for(int i=0;i<3;++i){system[i][3]=rhs[i];for(int j=0;j<3;++j)system[i][j]=normal[i][j];system[i][i]+=1.e-6;}
        for(int i=0;i<3;++i) {
            int best=i;for(int j=i+1;j<3;++j)if(std::fabs(system[j][i])>std::fabs(system[best][i]))best=j;
            for(int j=0;j<4;++j)std::swap(system[i][j],system[best][j]);
            const double divisor=system[i][i];for(int j=0;j<4;++j)system[i][j]/=divisor;
            for(int k=0;k<3;++k)if(k!=i){const double factor=system[k][i];for(int j=0;j<4;++j)system[k][j]-=factor*system[i][j];}
        }
        Vec center{float(system[0][3]),float(system[1][3]),float(system[2][3])};
        center.y=std::clamp(center.y,-2.2f,.15f);
        const float radius=Length(Horizontal(center));if(radius>1.2f){center.x*=1.2f/radius;center.z*=1.2f/radius;}
        const float c[]={center.x,center.y,center.z};double error=squaredTarget;
        for(int i=0;i<3;++i){error-=2*c[i]*rhs[i];for(int j=0;j<3;++j)error+=c[i]*normal[i][j]*c[j];}
        result.error=float(std::sqrt(std::max(0.,error)/observations));
        result.travel=float(std::sqrt(squaredTravel/observations));result.relative=center;result.valid=true;return result;
    }
};
inline PivotFit StationaryPivot(const Pose& before,const Pose& after){PivotSolver solver;solver.AddPose(before,after);return solver.Solve();}

enum class Mode { Quiet, Glance, Turn, Step, Uncertain };
struct Evidence {
    Mode mode=Mode::Quiet;RigidMotion fit{};PivotFit pivot{};
    float linear=0,angularAllowance=0,travel=0;double duration=0;bool decisive=false,straight=false;
};
inline float PairYaw(const Pose& p){const Vec across=Sub(p.point[2],p.point[1]);return std::atan2(-across.z,across.x);}
inline float FacingChange(const Pose& a,const Pose& b) {
    const float reference=Angle(PairYaw(b)-PairYaw(a));
    if(!a.oriented || !b.oriented)return reference;
    float angles[3]{};
    for(int d=0;d<3;++d){Basis r{};
        for(int i=0;i<3;++i)for(int j=0;j<3;++j)for(int k=0;k<3;++k)
            r.r[i][j]+=b.orientation[d].r[i][k]*a.orientation[d].r[j][k]*(i==2?-1.f:1.f)*(j==2?-1.f:1.f);
        angles[d]=Angle(std::atan2(r.r[0][2]-r.r[2][0],r.r[0][0]+r.r[2][2])-reference);
    }
    std::sort(angles,angles+3);return Angle(reference+angles[1]);
}
inline Vec Center(const Pose& p){return Scale(Add(Add(p.eye,p.point[1]),p.point[2]),1.f/3);}
inline Evidence Evaluate(const Pose& a,const Pose& b,const PivotFit* path=nullptr) {
    Evidence e;e.duration=b.time-a.time;e.fit=Fit(a,b);e.pivot=path?*path:StationaryPivot(a,b);
    const Vec head=Horizontal(Sub(b.eye,a.eye)),left=Horizontal(Sub(b.point[1],a.point[1])),right=Horizontal(Sub(b.point[2],a.point[2]));
    const float headTravel=Length(head);const Vec translation=Scale(Add(Add(head,left),right),1.f/3);
    e.linear=Length(translation);e.travel=(headTravel+Length(left)+Length(right))/3;
    if(std::max(headTravel,e.travel)<.006f && std::fabs(e.fit.yaw)<.025f)return e;
    const float translationError=std::max({Length(Sub(head,translation)),Length(Sub(left,translation)),Length(Sub(right,translation))});
    e.straight=e.fit.angle<.005f && e.fit.error<.001f && translationError<.001f && (!e.pivot.valid || e.pivot.error>.95f*e.pivot.travel);
    const bool shared=translationError<.008f+e.linear*.40f && std::min({headTravel,Length(left),Length(right)})>.25f*e.linear;
    const bool planted=e.pivot.valid && e.pivot.error<.006f+e.pivot.travel*.36f;
    const float turn=e.fit.yaw,headTurn=Angle(b.headYaw-a.headYaw);
    const float handSweep=Length(Scale(Add(left,right),.5f));
    const bool nearAxis=Length(Horizontal(Sub(b.point[0],a.point[0])))<2*std::sin(std::fabs(turn)*.5f)*.25f+.003f;
    if(std::fabs(turn)>.035f && headTurn*turn>0 &&
       std::fabs(headTurn)>.7f*std::fabs(turn) && std::fabs(headTurn)<1.3f*std::fabs(turn) &&
       handSweep>headTravel*1.3f && nearAxis && e.fit.error<(e.pivot.valid?.008f+e.travel*.15f:.001f) &&
       std::fabs(turn)>e.fit.angle*.80f) {
        e.mode=Mode::Turn;e.decisive=true;return e;
    }
    if(planted){e.mode=Mode::Glance;e.decisive=e.travel>.012f;return e;}
    e.angularAllowance=2*std::sin(e.fit.angle*.5f)*.60f;
    const bool unresolvedArc=!e.pivot.valid && e.linear<=e.angularAllowance+.012f;
    if(shared && !unresolvedArc && e.linear>.015f && (e.pivot.valid || translationError<.001f+e.linear*.05f)) {
        e.mode=Mode::Step;e.decisive=true;return e;
    }
    // A changed posture is not proof of either walking or planted feet. Keep
    // the outstanding movement reference while waiting for informative poses.
    e.mode=Mode::Uncertain;return e;
}

struct Estimator {
    struct Sample {Pose pose{};Vec position{};float facing=0;};
    std::array<Sample,256> samples{};int count=0,next=0;
    bool valid=false,haveStepOrigin=false,haveTurnOrigin=false;Mode mode=Mode::Quiet;
    Vec position{};float facing=0;Pose previous{};Sample stepOrigin{},turnOrigin{};
    Evidence evidence{};double stepSince=-1,turnSince=-1,lastStepApplied=-INFINITY,lastTurnApplied=-INFINITY,lastStepMotion=-INFINITY,lastTurnEvidence=-INFINITY,stepBoundary=-INFINITY;Sample pendingTurn{},pendingStep{};
    void Reset(){*this={};}
    void Capture(const Pose& p,Vec anchor,float yaw) {
        Reset();valid=true;position=anchor;facing=yaw;previous=p;
        samples[0]={p,position,facing};count=1;next=1;
    }
    void Update(const Pose& p) {
        if(!valid)return;
        if(p.time<previous.time || p.time-previous.time>.5){Capture(p,position,facing);return;}
        Sample reference{},earliestStep{},glanceReference{};
        Evidence glanceEvidence{};
        bool selected=false,haveEarlierStep=false,recentGlance=false,confirmedGlance=false;evidence={};
        const Vec currentHead=Horizontal(Sub(p.eye,previous.eye));
        const Vec currentLeft=Horizontal(Sub(p.point[1],previous.point[1])),currentRight=Horizontal(Sub(p.point[2],previous.point[2]));
        const auto agrees=[&](Vec hand){return Dot(currentHead,hand)>.7f*Length(currentHead)*Length(hand);};
        const bool currentShared=Length(currentHead)>.00005f && agrees(currentLeft) && agrees(currentRight);
        for(double age:{.04,.08,.12,.24,.40,.60,1.0,1.5,p.time-stepBoundary}) {
            const Sample* found=nullptr;double error=1.e9;
            for(int k=0;k<count;++k) {
                const auto& s=samples[(next-count+k+256)%256];const double elapsed=p.time-s.pose.time;
                if(elapsed<.025 || elapsed>1.65)continue;
                if(std::fabs(elapsed-age)<error){error=std::fabs(elapsed-age);found=&s;}
            }
            if(!found || error>.035)continue;
            PivotSolver path;
            for(int k=0;k<count;++k){const auto& s=samples[(next-count+k+256)%256];if(s.pose.time>found->pose.time)path.AddPose(found->pose,s.pose);}
            path.AddPose(found->pose,p);const auto pivot=path.Solve();
            const auto candidate=Evaluate(found->pose,p,&pivot);
            // Short intervals can identify the beginning of a glance before a
            // longer window has shed the preceding walk. They can suspend a
            // step, but do not grant a new step or turn by themselves.
            if(age<.1){
                if(candidate.pivot.valid && candidate.pivot.error<.002f+.2f*candidate.pivot.travel &&
                   std::fabs(Angle(p.headYaw-found->pose.headYaw))>.02f && candidate.mode!=Mode::Turn){
                    recentGlance=true;glanceEvidence=candidate;glanceReference=*found;confirmedGlance=confirmedGlance || std::fabs(Angle(p.headYaw-found->pose.headYaw))>.06f;
                }
                continue;
            }
            if(candidate.mode==Mode::Step && found->pose.time<stepBoundary)continue;
            if(candidate.mode==Mode::Step && candidate.decisive && currentShared) {
                const Vec travel=Horizontal(Sub(Center(p),Center(found->pose)));
                bool coherent=Dot(travel,currentHead)>0;float progress=-.005f;
                const float distance=Length(travel);const Vec direction=Scale(travel,1/std::max(.00001f,distance));
                for(int k=0;k<count && coherent;++k){const auto& past=samples[(next-count+k+256)%256];
                    if(past.pose.time<=found->pose.time)continue;
                    const Vec delta=Horizontal(Sub(Center(past.pose),Center(found->pose)));
                    const float along=Dot(delta,direction);
                    const Vec h=Horizontal(Sub(past.pose.eye,found->pose.eye));
                    const Vec l=Horizontal(Sub(past.pose.point[1],found->pose.point[1])),r=Horizontal(Sub(past.pose.point[2],found->pose.point[2]));
                    if(along<progress-.008f || Length(Sub(delta,Scale(direction,along)))>.008f+distance*.2f ||
                       (!p.oriented && (Length(Sub(l,h))>.006f+distance*.30f || Length(Sub(r,h))>.006f+distance*.30f)))coherent=false;
                    progress=std::max(progress,along);
                }
                if(coherent){earliestStep=*found;haveEarlierStep=true;
                    if(candidate.duration>=.4 && candidate.pivot.valid && candidate.pivot.error>.006f+.65f*candidate.pivot.travel &&
                       (!selected || evidence.mode==Mode::Glance || evidence.mode==Mode::Quiet)) {
                        reference=*found;evidence=candidate;selected=true;
                    }
                }
            }
            if(candidate.decisive && !selected){reference=*found;evidence=candidate;selected=true;}
        }
        mode=selected?evidence.mode:Mode::Quiet;
        if(recentGlance && mode!=Mode::Turn){mode=Mode::Glance;haveEarlierStep=false;evidence=glanceEvidence;reference=glanceReference;}
        const float leftFresh=Length(Horizontal(Sub(p.point[1],previous.point[1])));
        const float rightFresh=Length(Horizontal(Sub(p.point[2],previous.point[2])));
        const bool freshHands=leftFresh>1.e-6f && rightFresh>1.e-6f;
        const bool plantedGlance=recentGlance || (mode==Mode::Glance && std::fabs(Angle(p.headYaw-reference.pose.headYaw))>.035f);
        // Once the angular change is clear, old walking samples must not
        // re-acquire a step during this glance. Keep the last accepted endpoint
        // available so resuming real walking does not throw away its distance.
        if(confirmedGlance)stepBoundary=lastStepApplied;
        const bool continuing=haveStepOrigin && freshHands && currentShared && !plantedGlance && mode!=Mode::Turn;
        if(mode==Mode::Turn || (haveStepOrigin && !continuing && p.time-lastStepMotion>.12)){haveStepOrigin=false;stepSince=-1;}
        const bool stepSupported=(mode==Mode::Step || continuing) && freshHands && currentShared &&
            (haveStepOrigin || (haveEarlierStep && Length(Horizontal(Sub(Center(p),Center(earliestStep.pose))))>(evidence.straight?.015f:.04f)));
        if(!stepSupported)stepSince=-1;else if(stepSince<0){stepSince=p.time;pendingStep=haveEarlierStep?earliestStep:reference;}
        else if(!haveStepOrigin && haveEarlierStep && earliestStep.pose.time<pendingStep.pose.time)pendingStep=earliestStep;
        const bool turnSupported=mode==Mode::Turn && freshHands;
        // Brief inconclusive samples pause output without erasing the turn's
        // pending angle. Otherwise slow/interrupted turns restart the 8-degree
        // acquisition on every gap. A step or sustained gap ends this history.
        if(turnSupported){
            if(turnSince<0){turnSince=p.time;pendingTurn=reference;}
            lastTurnEvidence=p.time;
        } else if(mode==Mode::Step || p.time-lastTurnEvidence>.3){turnSince=-1;haveTurnOrigin=false;}
        if(stepSupported && (haveStepOrigin || p.time-stepSince>=.06)) {
            haveTurnOrigin=false;
            if(!haveStepOrigin){stepOrigin=pendingStep;haveStepOrigin=true;}
            lastStepMotion=p.time;
            const Vec delta=Horizontal(Sub(p.eye,stepOrigin.pose.eye));
            const Vec target=Add(stepOrigin.position,delta);
            if(Dot(Sub(target,position),currentHead)>0) {
                position=target;
                // Confirmation explains past poses in the acquisition interval.
                // Rebase those samples as well: retaining their formerly held
                // positions causes the next acquisition to lose accepted travel.
                for(int k=0;k<count;++k){auto& past=samples[(next-count+k+256)%256];
                    if(past.pose.time>=stepOrigin.pose.time && past.pose.time>lastStepApplied)
                        past.position=Add(stepOrigin.position,Horizontal(Sub(past.pose.eye,stepOrigin.pose.eye)));}
                lastStepApplied=p.time;
            }
        } else if(turnSupported && (haveTurnOrigin || (p.time-turnSince>=.06 && std::fabs(FacingChange(pendingTurn.pose,p))>=.14f))) {
            haveStepOrigin=false;
            if(!haveTurnOrigin){turnOrigin=pendingTurn;haveTurnOrigin=true;}
            facing=Angle(turnOrigin.facing+FacingChange(turnOrigin.pose,p));
            for(int k=0;k<count;++k){auto& past=samples[(next-count+k+256)%256];
                if(past.pose.time>=turnOrigin.pose.time && past.pose.time>lastTurnApplied)
                    past.facing=Angle(turnOrigin.facing+FacingChange(turnOrigin.pose,past.pose));}
            lastTurnApplied=p.time;
        }
        if(count==0 || p.time-samples[(next+255)%256].pose.time>=.008) {
            samples[next]={p,position,facing};next=(next+1)%256;count=std::min(256,count+1);
        }
        previous=p;
    }
};
}
