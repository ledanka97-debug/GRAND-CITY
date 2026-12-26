#include <emscripten.h>
#include <emscripten/html5.h>
#include <GLES3/gl3.h>

#include "core/Math.h"
#include "game/Components.h"
#include "game/VehicleSystem.h"
#include "physics/CollisionWorld.h"
#include "render/Renderer.h"
#include "world/WorldStreamer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <vector>

namespace grand {
constexpr float WORLD_LIMIT = 104.0f;
constexpr float PLAYER_RADIUS = 0.48f;

class Game {
public:
    bool Initialize(){
        EmscriptenWebGLContextAttributes a;emscripten_webgl_init_context_attributes(&a);a.alpha=EM_FALSE;a.depth=EM_TRUE;a.antialias=EM_TRUE;a.majorVersion=2;a.minorVersion=0;
        context_=emscripten_webgl_create_context("#game",&a);if(context_<=0||emscripten_webgl_make_context_current(context_)!=EMSCRIPTEN_RESULT_SUCCESS)return false;
        if(!renderer_.Initialize())return false;renderer_.BuildWorld(buildings_);
        cars_={
            {{-3.7f,0,-24},0,0,{.72f,.12f,.10f},false,false},
            {{3.7f,0,-48},PI,0,{.12f,.30f,.62f},false,false},
            {{-3.7f,0,48},0,0,{.78f,.68f,.28f},false,false},
            {{3.7f,0,72},PI,0,{.18f,.42f,.31f},false,false},
            {{-3.7f,0,-88},0,7.0f,{.72f,.72f,.68f},false,true},
            {{3.7f,0,-70},PI,8.0f,{.10f,.35f,.62f},false,true},
            {{-3.7f,0,-18},0,6.5f,{.68f,.18f,.12f},false,true},
            {{3.7f,0,12},PI,7.5f,{.78f,.65f,.28f},false,true},
            {{-3.7f,0,55},0,8.5f,{.20f,.42f,.30f},false,true},
            {{3.7f,0,86},PI,6.8f,{.68f,.68f,.70f},false,true}
        };
        renderer_.Resize();emscripten_set_resize_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW,this,EM_TRUE,ResizeCallback);
        emscripten_set_keydown_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW,this,EM_TRUE,KeyCallback);emscripten_set_keyup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW,this,EM_TRUE,KeyCallback);
        emscripten_set_mousemove_callback(EMSCRIPTEN_EVENT_TARGET_DOCUMENT,this,EM_TRUE,MouseCallback);emscripten_set_click_callback("#game",this,EM_TRUE,ClickCallback);
        lastTime_=emscripten_get_now();return true;
    }
    void Frame(){
        double now=emscripten_get_now();float dt=std::min(float((now-lastTime_)/1000.0),.035f);lastTime_=now;Update(dt);
        Vec3 target=player_.position+Vec3{0,1.35f,0};float dist=playerInCar_?10.5f:7.8f;
        Vec3 camera{target.x-std::sin(cameraYaw_)*std::cos(cameraPitch_)*dist,target.y+(playerInCar_?3.0f:2.0f)+std::sin(cameraPitch_)*dist,target.z+std::cos(cameraYaw_)*std::cos(cameraPitch_)*dist};
        renderer_.Render(camera,target,player_,cars_);
    }
private:
    Renderer renderer_;world::WorldStreamer worldStreamer_;Player player_;std::vector<Box> buildings_;std::vector<Car> cars_;EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context_=0;
    bool keys_[512]{};bool playerInCar_=false;int activeCar_=-1;float cameraYaw_=0,cameraPitch_=.16f;double lastTime_=0;
    static EM_BOOL ResizeCallback(int,const EmscriptenUiEvent*,void* u){static_cast<Game*>(u)->renderer_.Resize();return EM_TRUE;}
    static EM_BOOL KeyCallback(int type,const EmscriptenKeyboardEvent* e,void* u){
        auto* g=static_cast<Game*>(u);if(e->keyCode<512){bool down=type==EMSCRIPTEN_EVENT_KEYDOWN;if(down&&!g->keys_[e->keyCode]&&e->keyCode==69)g->ToggleCar();g->keys_[e->keyCode]=down;}return EM_TRUE;
    }
    static EM_BOOL MouseCallback(int,const EmscriptenMouseEvent* e,void* u){
        auto* g=static_cast<Game*>(u);EmscriptenPointerlockChangeEvent p{};if(emscripten_get_pointerlock_status(&p)==EMSCRIPTEN_RESULT_SUCCESS&&p.isActive){g->cameraYaw_-=float(e->movementX)*.0022f;g->cameraPitch_=std::clamp(g->cameraPitch_+float(e->movementY)*.0018f,-.12f,.72f);}return EM_TRUE;
    }
    static EM_BOOL ClickCallback(int,const EmscriptenMouseEvent*,void*){emscripten_request_pointerlock("#game",EM_FALSE);return EM_TRUE;}
    bool Collides(float x,float z,float radius)const{
        // A hard, invisible perimeter prevents leaving the playable island.
        if(x<-WORLD_LIMIT+radius||x>WORLD_LIMIT-radius||z<-WORLD_LIMIT+radius||z>WORLD_LIMIT-radius)return true;
        for(const Box& b:buildings_){
            if(physics::CollisionWorld::CircleIntersectsBox(x,z,radius,b))return true;
        }
        // Cars use an oriented rectangular footprint, not a point-distance test.
        for(int i=0;i<int(cars_.size());++i){
            if(playerInCar_&&i==activeCar_)continue;
            const Car& c=cars_[i];
            const float dx=x-c.position.x,dz=z-c.position.z;
            const float cs=std::cos(c.yaw),sn=std::sin(c.yaw);
            const float lx=dx*cs-dz*sn,lz=dx*sn+dz*cs;
            const float qx=std::max(std::abs(lx)-1.05f,0.0f);
            const float qz=std::max(std::abs(lz)-2.12f,0.0f);
            if(qx*qx+qz*qz<=(radius+.12f)*(radius+.12f))return true;
        }
        return false;
    }
    void MoveWithCollision(float dx,float dz,float radius){
        // Substeps stop fast movement from tunnelling through thin obstacles.
        const float distance=std::sqrt(dx*dx+dz*dz);
        const int steps=std::max(1,int(std::ceil(distance/.18f)));
        const float sx=dx/float(steps),sz=dz/float(steps);
        for(int i=0;i<steps;i++){
            const float nx=player_.position.x+sx;
            if(!Collides(nx,player_.position.z,radius))player_.position.x=nx;
            const float nz=player_.position.z+sz;
            if(!Collides(player_.position.x,nz,radius))player_.position.z=nz;
        }
        player_.position.x=std::clamp(player_.position.x,-WORLD_LIMIT+radius,WORLD_LIMIT-radius);
        player_.position.z=std::clamp(player_.position.z,-WORLD_LIMIT+radius,WORLD_LIMIT-radius);
    }
    int NearbyCar() const {
        float best=6.0f;int found=-1;
        for(int i=0;i<int(cars_.size());++i){
            if(cars_[i].occupied)continue;
            float dx=player_.position.x-cars_[i].position.x;
            float dz=player_.position.z-cars_[i].position.z;
            float d=std::sqrt(dx*dx+dz*dz);
            if(d<best){best=d;found=i;}
        }
        return found;
    }
    void UpdateVehiclePrompt(){
        const bool visible=!playerInCar_&&NearbyCar()>=0;
        EM_ASM({
            const p=document.getElementById('vehiclePrompt');
            if(p)p.style.display=$0?'block':'none';
        },visible?1:0);
    }
    void ToggleCar(){
        if(playerInCar_){
            Car& c=cars_[activeCar_];
            playerInCar_=false;c.occupied=false;
            player_.position.x=c.position.x+std::cos(c.yaw)*2.3f;
            player_.position.z=c.position.z-std::sin(c.yaw)*2.3f;
            player_.position.y=0;activeCar_=-1;
            return;
        }
        const int found=NearbyCar();
        if(found>=0){
            activeCar_=found;playerInCar_=true;cars_[found].occupied=true;
            player_.position=cars_[found].position;player_.position.y=0;
            player_.verticalVelocity=0;
        }
    }
    void Update(float dt){
        worldStreamer_.Update(player_.position.x,player_.position.z);
        UpdateVehiclePrompt();
        // Ambient boulevard traffic: cars patrol their lanes and wrap around the district.
        for(int i=0;i<int(cars_.size());++i){
            Car& trafficCar=cars_[i];
            if(!trafficCar.traffic|| (playerInCar_&&i==activeCar_))continue;
            const float direction=trafficCar.yaw==0.0f?1.0f:-1.0f;
            const float nextZ=trafficCar.position.z+direction*trafficCar.speed*dt;
            bool blocked=false;
            for(int j=0;j<int(cars_.size());++j){
                if(i==j)continue;
                const float dx=trafficCar.position.x-cars_[j].position.x;
                const float dz=nextZ-cars_[j].position.z;
                if(dx*dx+dz*dz<5.2f*5.2f){blocked=true;break;}
            }
            if(!blocked)trafficCar.position.z=nextZ;
            if(trafficCar.position.z>WORLD_LIMIT-5)trafficCar.position.z=-WORLD_LIMIT+5;
            if(trafficCar.position.z<-WORLD_LIMIT+5)trafficCar.position.z=WORLD_LIMIT-5;
        }
        if(playerInCar_){
            Car& c=cars_[activeCar_];float throttle=float(keys_[87]||keys_[38])-float(keys_[83]||keys_[40]);float steer=float(keys_[68]||keys_[39])-float(keys_[65]||keys_[37]);
            const auto motion=vehicle::VehicleSystem::Step(c,throttle,steer,dt);
            const float nx=motion.nextX,nz=motion.nextZ;
            if(!Collides(nx,nz,1.5f)){c.position.x=nx;c.position.z=nz;}else c.speed=0;
            c.position.x=std::clamp(c.position.x,-WORLD_LIMIT+2,WORLD_LIMIT-2);c.position.z=std::clamp(c.position.z,-WORLD_LIMIT+2,WORLD_LIMIT-2);
            player_.position=c.position;player_.yaw=c.yaw;return;
        }
        float forward=float(keys_[87]||keys_[38])-float(keys_[83]||keys_[40]);float strafe=float(keys_[68])-float(keys_[65]);bool moving=forward!=0||strafe!=0;
        if(moving){float len=std::sqrt(forward*forward+strafe*strafe);forward/=len;strafe/=len;float speed=keys_[16]?8.5f:4.6f;
            float dx=std::sin(cameraYaw_)*forward+std::cos(cameraYaw_)*strafe,dz=-std::cos(cameraYaw_)*forward+std::sin(cameraYaw_)*strafe;
            MoveWithCollision(dx*speed*dt,dz*speed*dt,PLAYER_RADIUS);player_.yaw=std::atan2(dx,dz);player_.walkTime+=dt*(keys_[16]?13.0f:8.0f);
        }
        if(keys_[32]&&player_.grounded){player_.verticalVelocity=7.2f;player_.grounded=false;}
        player_.verticalVelocity-=18.0f*dt;player_.position.y+=player_.verticalVelocity*dt;
        if(player_.position.y<=0.0f){player_.position.y=0.0f;player_.verticalVelocity=0.0f;player_.grounded=true;}
        // Character is always grounded on the continuous terrain plane.
        if(player_.position.y<0.0f){player_.position.y=0.0f;player_.verticalVelocity=0.0f;player_.grounded=true;}
        player_.position.x=std::clamp(player_.position.x,-WORLD_LIMIT+PLAYER_RADIUS,WORLD_LIMIT-PLAYER_RADIUS);
        player_.position.z=std::clamp(player_.position.z,-WORLD_LIMIT+PLAYER_RADIUS,WORLD_LIMIT-PLAYER_RADIUS);
    }
};

static Game* g_game=nullptr;static void MainLoop(){if(g_game)g_game->Frame();}
}
int main(){
    grand::g_game=new grand::Game();
    if(!grand::g_game->Initialize()){EM_ASM({const e=document.getElementById('error');e.style.display='block';e.textContent='Grand Engine не смог создать WebGL 2 контекст. Проверь поддержку WebGL 2 в браузере.';});return 1;}
    emscripten_set_main_loop(grand::MainLoop,0,1);return 0;
}
