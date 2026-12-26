#include <emscripten.h>
#include <emscripten/html5.h>
#include <GLES3/gl3.h>
#include "world/TerrainMesh.h"
#include "world/WorldStreamer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <vector>

namespace grand {
constexpr float PI = 3.14159265358979323846f;
constexpr float WORLD_LIMIT = 104.0f;
constexpr float PLAYER_RADIUS = 0.48f;

struct Vec3 {
    float x{}, y{}, z{};
    Vec3 operator+(const Vec3& r) const { return {x+r.x,y+r.y,z+r.z}; }
    Vec3 operator-(const Vec3& r) const { return {x-r.x,y-r.y,z-r.z}; }
    Vec3 operator*(float s) const { return {x*s,y*s,z*s}; }
};
static float Dot(const Vec3& a,const Vec3& b){return a.x*b.x+a.y*b.y+a.z*b.z;}
static Vec3 Cross(const Vec3& a,const Vec3& b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
static Vec3 Normalize(const Vec3& v){float l=std::sqrt(Dot(v,v));return l>0.00001f?v*(1.0f/l):Vec3{};}

struct Mat4 {
    std::array<float,16> v{};
    static Mat4 Identity(){Mat4 m;m.v[0]=m.v[5]=m.v[10]=m.v[15]=1;return m;}
};
static Mat4 Multiply(const Mat4& a,const Mat4& b){
    Mat4 o;
    for(int c=0;c<4;c++)for(int r=0;r<4;r++)
        o.v[c*4+r]=a.v[r]*b.v[c*4]+a.v[4+r]*b.v[c*4+1]+a.v[8+r]*b.v[c*4+2]+a.v[12+r]*b.v[c*4+3];
    return o;
}
static Mat4 Translate(float x,float y,float z){Mat4 m=Mat4::Identity();m.v[12]=x;m.v[13]=y;m.v[14]=z;return m;}
static Mat4 Scale(float x,float y,float z){Mat4 m=Mat4::Identity();m.v[0]=x;m.v[5]=y;m.v[10]=z;return m;}
static Mat4 RotateY(float a){Mat4 m=Mat4::Identity();float c=std::cos(a),s=std::sin(a);m.v[0]=c;m.v[2]=-s;m.v[8]=s;m.v[10]=c;return m;}
static Mat4 Perspective(float fov,float aspect,float nearZ,float farZ){
    Mat4 m;float f=1.0f/std::tan(fov*.5f);
    m.v[0]=f/aspect;m.v[5]=f;m.v[10]=(farZ+nearZ)/(nearZ-farZ);
    m.v[11]=-1;m.v[14]=(2*farZ*nearZ)/(nearZ-farZ);return m;
}
static Mat4 LookAt(const Vec3& eye,const Vec3& target){
    Vec3 z=Normalize(eye-target),x=Normalize(Cross({0,1,0},z)),y=Cross(z,x);
    Mat4 m=Mat4::Identity();
    m.v[0]=x.x;m.v[1]=y.x;m.v[2]=z.x;m.v[4]=x.y;m.v[5]=y.y;m.v[6]=z.y;
    m.v[8]=x.z;m.v[9]=y.z;m.v[10]=z.z;m.v[12]=-Dot(x,eye);m.v[13]=-Dot(y,eye);m.v[14]=-Dot(z,eye);
    return m;
}
struct Color{float r,g,b;};
struct Object{Mat4 transform;Color color;};
struct Box{float minX,maxX,minZ,maxZ;};
struct Player{Vec3 position{0,0,8};float yaw=PI;float verticalVelocity=0;float walkTime=0;bool grounded=true;};
struct Car{Vec3 position;float yaw=0;float speed=0;Color color;bool occupied=false;bool traffic=false;};

class Renderer {
public:
    bool Initialize(){
        const char* vs=R"(#version 300 es
        layout(location=0) in vec3 aPosition;layout(location=1) in vec3 aNormal;
        uniform mat4 uMvp;uniform mat4 uModel;out vec3 vNormal;out vec3 vWorld;
        void main(){vec4 w=uModel*vec4(aPosition,1.0);vWorld=w.xyz;vNormal=mat3(uModel)*aNormal;gl_Position=uMvp*vec4(aPosition,1.0);})";
        const char* fs=R"(#version 300 es
        precision highp float;in vec3 vNormal;in vec3 vWorld;uniform vec3 uColor;uniform vec3 uCamera;out vec4 outColor;
        void main(){vec3 n=normalize(vNormal);vec3 l=normalize(vec3(-.42,.86,.30));float d=max(dot(n,l),0.0);vec3 c=uColor*(.52+.34*max(n.y,0.0)+d*.48);float f=clamp((length(vWorld-uCamera)-95.0)/190.0,0.0,.78);c=mix(c,vec3(.55,.72,.76),f);outColor=vec4(c,1.0);})";
        GLuint vertex=Compile(GL_VERTEX_SHADER,vs),fragment=Compile(GL_FRAGMENT_SHADER,fs);
        if(!vertex||!fragment)return false;
        program_=glCreateProgram();glAttachShader(program_,vertex);glAttachShader(program_,fragment);glLinkProgram(program_);
        glDeleteShader(vertex);glDeleteShader(fragment);GLint ok=0;glGetProgramiv(program_,GL_LINK_STATUS,&ok);
        if(!ok){program_=0;return false;}
        mvpLocation_=glGetUniformLocation(program_,"uMvp");modelLocation_=glGetUniformLocation(program_,"uModel");
        colorLocation_=glGetUniformLocation(program_,"uColor");cameraLocation_=glGetUniformLocation(program_,"uCamera");
        BuildCube();BuildTerrain();glEnable(GL_DEPTH_TEST);glEnable(GL_CULL_FACE);glCullFace(GL_BACK);glClearColor(.55f,.72f,.76f,1);
        return true;
    }
    void Resize(){
        EM_ASM({const c=document.getElementById('game');const d=Math.min(window.devicePixelRatio||1,1.5);c.width=Math.max(1,Math.floor(innerWidth*d));c.height=Math.max(1,Math.floor(innerHeight*d));});
        int w=0,h=0;emscripten_get_canvas_element_size("#game",&w,&h);w=std::max(w,1);h=std::max(h,1);
        glViewport(0,0,w,h);projection_=Perspective(PI/3,float(w)/float(h),.1f,420);
    }
    void Render(const Vec3& camera,const Vec3& target,const Player& player,const std::vector<Car>& cars){
        glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);glUseProgram(program_);
        Mat4 vp=Multiply(projection_,LookAt(camera,target));glUniform3f(cameraLocation_,camera.x,camera.y,camera.z);
        DrawTerrain(vp);
        for(const auto& o:world_)Draw(o,vp);
        for(const auto& car:cars)DrawCar(car,vp);
        if(!playerInCar_)DrawCharacter(player,vp);
    }
    void BuildWorld(std::vector<Box>& buildingBoxes){
        // The top of the terrain is exactly Y=0: the same height used by character physics.
        // The ground is an indexed terrain mesh, not a giant cube.
        // Main boulevard: buildings are deliberately kept outside this road corridor.
        Add(0,-.02f,0,14,.12f,220,{.105f,.13f,.15f});
        Add(-9,.02f,0,3,.18f,220,{.58f,.57f,.51f});Add(9,.02f,0,3,.18f,220,{.58f,.57f,.51f});
        Add(0,.01f,0,.12f,.025f,220,{.86f,.75f,.52f});
        for(int z=-105;z<=105;z+=10)Add(0,.045f,float(z),.11f,.025f,4,{.83f,.78f,.63f});
        for(int side:{-1,1}){
            for(int z=-90;z<=90;z+=30){
                Add(float(side*25),.0f,float(z),22,.12f,25,{.57f,.57f,.51f});
                Add(float(side*55),-.10f,float(z),28,.1f,25,{.76f,.66f,.49f});
            }
            for(int z=-90;z<=90;z+=18){float px=float(side*13);AddPalm(px,float(z),6.2f+Random()*1.2f);buildingBoxes.push_back({px-.55f,px+.55f,float(z)-.55f,float(z)+.55f});}
        }
        const Color palette[]={{.76f,.68f,.54f},{.22f,.38f,.49f},{.65f,.34f,.36f},{.76f,.62f,.39f},{.79f,.81f,.76f},{.21f,.40f,.31f}};
        for(int side:{-1,1})for(int bx=0;bx<3;bx++)for(int bz=-3;bz<=3;bz++){
            float x=float(side*(25+bx*25)),z=float(bz*30);
            // Leave the boulevard and cross-street gaps clear.
            if(std::abs(z)<12)continue;
            float w=13+Random()*4,d=13+Random()*5,h=11+Random()*27;
            Color color=palette[int(Random()*6)];
            Add(x,h*.5f,z,w,h,d,color);buildingBoxes.push_back({x-w*.5f-.25f,x+w*.5f+.25f,z-d*.5f-.25f,z+d*.5f+.25f});
            Add(x,h+.12f,z,w+.25f,.22f,d+.25f,{.20f,.23f,.23f});
            int floors=int(h/3.0f);
            for(int floor=0;floor<floors;floor++)for(int face:{-1,1})for(int window=-1;window<=1;window++)
                Add(x+float(window)*w*.29f,1.2f+float(floor)*2.65f,z+float(face)*(d*.5f+.02f),w*.17f,1.05f,.04f,{.13f,.34f,.40f});
        }
    }
    void SetPlayerInCar(bool value){playerInCar_=value;}
private:
    GLuint program_=0,vao_=0,vbo_=0,terrainVao_=0,terrainVbo_=0,terrainIbo_=0;GLsizei terrainIndexCount_=0;GLint mvpLocation_=-1,modelLocation_=-1,colorLocation_=-1,cameraLocation_=-1;
    Mat4 projection_=Mat4::Identity();std::vector<float> vertices_;std::vector<Object> world_;uint32_t randomState_=71423;bool playerInCar_=false;
    float Random(){randomState_=randomState_*1664525u+1013904223u;return float(randomState_)/4294967295.0f;}
    static GLuint Compile(GLenum type,const char* src){GLuint s=glCreateShader(type);glShaderSource(s,1,&src,nullptr);glCompileShader(s);GLint ok=0;glGetShaderiv(s,GL_COMPILE_STATUS,&ok);if(!ok){glDeleteShader(s);return 0;}return s;}
    void BuildCube(){
        const float f[6][4][3]={
            {{-.5f,-.5f,.5f},{.5f,-.5f,.5f},{.5f,.5f,.5f},{-.5f,.5f,.5f}},{{.5f,-.5f,-.5f},{-.5f,-.5f,-.5f},{-.5f,.5f,-.5f},{.5f,.5f,-.5f}},
            {{.5f,-.5f,.5f},{.5f,-.5f,-.5f},{.5f,.5f,-.5f},{.5f,.5f,.5f}},{{-.5f,-.5f,-.5f},{-.5f,-.5f,.5f},{-.5f,.5f,.5f},{-.5f,.5f,-.5f}},
            {{-.5f,.5f,.5f},{.5f,.5f,.5f},{.5f,.5f,-.5f},{-.5f,.5f,-.5f}},{{-.5f,-.5f,-.5f},{.5f,-.5f,-.5f},{.5f,-.5f,.5f},{-.5f,-.5f,.5f}}};
        const float n[6][3]={{0,0,1},{0,0,-1},{1,0,0},{-1,0,0},{0,1,0},{0,-1,0}};const int order[6]={0,1,2,0,2,3};
        for(int a=0;a<6;a++)for(int k:order){for(int j=0;j<3;j++)vertices_.push_back(f[a][k][j]);for(int j=0;j<3;j++)vertices_.push_back(n[a][j]);}
        glGenVertexArrays(1,&vao_);glBindVertexArray(vao_);glGenBuffers(1,&vbo_);glBindBuffer(GL_ARRAY_BUFFER,vbo_);
        glBufferData(GL_ARRAY_BUFFER,GLsizeiptr(vertices_.size()*sizeof(float)),vertices_.data(),GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,6*sizeof(float),(void*)0);
        glEnableVertexAttribArray(1);glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,6*sizeof(float),(void*)(3*sizeof(float)));glBindVertexArray(0);
    }
    void BuildTerrain(){
        const auto mesh=world::BuildUrbanTerrain(110.0f,96);
        terrainIndexCount_=static_cast<GLsizei>(mesh.indices.size());
        glGenVertexArrays(1,&terrainVao_);glBindVertexArray(terrainVao_);
        glGenBuffers(1,&terrainVbo_);glBindBuffer(GL_ARRAY_BUFFER,terrainVbo_);
        glBufferData(GL_ARRAY_BUFFER,GLsizeiptr(mesh.vertices.size()*sizeof(world::TerrainVertex)),mesh.vertices.data(),GL_STATIC_DRAW);
        glGenBuffers(1,&terrainIbo_);glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,terrainIbo_);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER,GLsizeiptr(mesh.indices.size()*sizeof(std::uint32_t)),mesh.indices.data(),GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(world::TerrainVertex),(void*)offsetof(world::TerrainVertex,px));
        glEnableVertexAttribArray(1);glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,sizeof(world::TerrainVertex),(void*)offsetof(world::TerrainVertex,nx));
        glBindVertexArray(0);
    }
    void DrawTerrain(const Mat4& vp){
        if(!terrainVao_)return;
        const Mat4 model=Mat4::Identity();
        glUniformMatrix4fv(mvpLocation_,1,GL_FALSE,vp.v.data());
        glUniformMatrix4fv(modelLocation_,1,GL_FALSE,model.v.data());
        glUniform3f(colorLocation_,.31f,.43f,.29f);
        glBindVertexArray(terrainVao_);glDrawElements(GL_TRIANGLES,terrainIndexCount_,GL_UNSIGNED_INT,nullptr);glBindVertexArray(0);
    }
    void Add(float x,float y,float z,float sx,float sy,float sz,Color c){world_.push_back({Multiply(Translate(x,y,z),Scale(sx,sy,sz)),c});}
    void AddPalm(float x,float z,float h){Add(x,h*.5f,z,.22f,h,.22f,{.36f,.25f,.16f});for(int i=0;i<7;i++){float a=float(i)*2*PI/7;world_.push_back({Multiply(Translate(x+std::cos(a)*1.05f,h+.12f,z+std::sin(a)*1.05f),Multiply(RotateY(a),Scale(1.45f,.16f,.38f))),{.16f,.35f,.23f}});}}
    void DrawObject(const Object& o,const Mat4& vp){Mat4 mvp=Multiply(vp,o.transform);glUniformMatrix4fv(mvpLocation_,1,GL_FALSE,mvp.v.data());glUniformMatrix4fv(modelLocation_,1,GL_FALSE,o.transform.v.data());glUniform3f(colorLocation_,o.color.r,o.color.g,o.color.b);glBindVertexArray(vao_);glDrawArrays(GL_TRIANGLES,0,36);}
    void Draw(const Object& o,const Mat4& vp){DrawObject(o,vp);}
    void Part(const Mat4& root,const Mat4& vp,float x,float y,float z,float sx,float sy,float sz,Color c){DrawObject({Multiply(root,Multiply(Translate(x,y,z),Scale(sx,sy,sz))),c},vp);}
    void DrawCar(const Car& car,const Mat4& vp){
        Mat4 root=Multiply(Translate(car.position.x,car.position.y,car.position.z),RotateY(car.yaw));
        Part(root,vp,0,.62f,0,2.0f,.62f,4.1f,car.color);
        Part(root,vp,0,1.08f,-.25f,1.62f,.62f,1.9f,{.12f,.22f,.27f});
        Part(root,vp,0,1.43f,-.25f,1.55f,.08f,1.7f,{.18f,.35f,.40f});
        for(float x:{-1.02f,1.02f})for(float z:{-1.25f,1.25f})Part(root,vp,x,.34f,z,.28f,.55f,.72f,{.035f,.04f,.045f});
        Part(root,vp,0,.68f,2.08f,1.45f,.18f,.08f,{.88f,.82f,.62f});
        Part(root,vp,0,.68f,-2.08f,1.45f,.18f,.08f,{.72f,.12f,.09f});
    }
    void DrawCharacter(const Player& p,const Mat4& vp){
        float swing=std::sin(p.walkTime)*.38f;Mat4 root=Multiply(Translate(p.position.x,p.position.y,p.position.z),RotateY(p.yaw));
        Part(root,vp,0,1.45f,0,.52f,.72f,.30f,{.13f,.23f,.27f});Part(root,vp,0,2.02f,0,.42f,.43f,.40f,{.70f,.47f,.34f});
        Part(root,vp,-.16f,.68f,.02f,.22f,.72f,.25f,{.12f,.16f,.20f});Part(root,vp,.16f,.68f,-.02f,.22f,.72f,.25f,{.12f,.16f,.20f});
        Part(root,vp,-.16f,.15f,.08f,.24f,.20f,.38f,{.07f,.08f,.09f});Part(root,vp,.16f,.15f,.08f,.24f,.20f,.38f,{.07f,.08f,.09f});
        Part(root,vp,-.35f,1.45f,0,.19f,.66f,.20f,{.13f,.23f,.27f});Part(root,vp,.35f,1.45f,0,.19f,.66f,.20f,{.13f,.23f,.27f});
        (void)swing;
    }
};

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
            const float qx=std::clamp(x,b.minX,b.maxX),qz=std::clamp(z,b.minZ,b.maxZ);
            const float dx=x-qx,dz=z-qz;
            if(dx*dx+dz*dz<=radius*radius)return true;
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
            c.speed+=throttle*12.0f*dt;c.speed*=std::pow(.985f,dt*60.0f);c.speed=std::clamp(c.speed,-8.0f,22.0f);
            c.yaw+=steer*dt*(.75f+std::abs(c.speed)*.055f)*(c.speed>=0?1.0f:-1.0f);
            float nx=c.position.x+std::sin(c.yaw)*c.speed*dt,nz=c.position.z+std::cos(c.yaw)*c.speed*dt;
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