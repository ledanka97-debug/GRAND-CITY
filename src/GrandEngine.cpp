#include <emscripten.h>
#include <emscripten/html5.h>
#include <GLES3/gl3.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace grand
{
constexpr float PI = 3.14159265358979323846f;

struct Vec3
{
    float x{}, y{}, z{};
    Vec3 operator+(const Vec3& r) const { return {x+r.x,y+r.y,z+r.z}; }
    Vec3 operator-(const Vec3& r) const { return {x-r.x,y-r.y,z-r.z}; }
    Vec3 operator*(float s) const { return {x*s,y*s,z*s}; }
};

static float Dot(const Vec3& a,const Vec3& b){return a.x*b.x+a.y*b.y+a.z*b.z;}
static Vec3 Cross(const Vec3& a,const Vec3& b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
static Vec3 Normalize(const Vec3& v){float l=std::sqrt(Dot(v,v));return l>0.00001f?v*(1.0f/l):Vec3{};}

struct Mat4
{
    std::array<float,16> v{};
    static Mat4 Identity(){Mat4 m;m.v[0]=m.v[5]=m.v[10]=m.v[15]=1;return m;}
};

static Mat4 Multiply(const Mat4& a,const Mat4& b)
{
    Mat4 o;
    for(int c=0;c<4;c++)for(int r=0;r<4;r++)
        o.v[c*4+r]=a.v[r]*b.v[c*4]+a.v[4+r]*b.v[c*4+1]+a.v[8+r]*b.v[c*4+2]+a.v[12+r]*b.v[c*4+3];
    return o;
}
static Mat4 Translate(float x,float y,float z){Mat4 m=Mat4::Identity();m.v[12]=x;m.v[13]=y;m.v[14]=z;return m;}
static Mat4 Scale(float x,float y,float z){Mat4 m=Mat4::Identity();m.v[0]=x;m.v[5]=y;m.v[10]=z;return m;}
static Mat4 RotateY(float a){Mat4 m=Mat4::Identity();float c=std::cos(a),s=std::sin(a);m.v[0]=c;m.v[2]=-s;m.v[8]=s;m.v[10]=c;return m;}
static Mat4 Perspective(float fov,float aspect,float nearZ,float farZ)
{
    Mat4 m;float f=1.0f/std::tan(fov*.5f);
    m.v[0]=f/aspect;m.v[5]=f;m.v[10]=(farZ+nearZ)/(nearZ-farZ);
    m.v[11]=-1;m.v[14]=(2*farZ*nearZ)/(nearZ-farZ);return m;
}
static Mat4 LookAt(const Vec3& eye,const Vec3& target)
{
    Vec3 z=Normalize(eye-target),x=Normalize(Cross({0,1,0},z)),y=Cross(z,x);
    Mat4 m=Mat4::Identity();
    m.v[0]=x.x;m.v[1]=y.x;m.v[2]=z.x;
    m.v[4]=x.y;m.v[5]=y.y;m.v[6]=z.y;
    m.v[8]=x.z;m.v[9]=y.z;m.v[10]=z.z;
    m.v[12]=-Dot(x,eye);m.v[13]=-Dot(y,eye);m.v[14]=-Dot(z,eye);
    return m;
}

struct Color{float r,g,b;};
struct Object{Mat4 transform;Color color;};
struct Player{Vec3 position{0,0,7};float yaw=PI;float verticalVelocity=0;float walkTime=0;bool grounded=true;};

class Renderer
{
public:
    bool Initialize()
    {
        const char* vs=R"(#version 300 es
        layout(location=0) in vec3 aPosition;
        layout(location=1) in vec3 aNormal;
        uniform mat4 uMvp;
        uniform mat4 uModel;
        out vec3 vNormal;
        out vec3 vWorld;
        void main(){vec4 world=uModel*vec4(aPosition,1.0);vWorld=world.xyz;vNormal=mat3(uModel)*aNormal;gl_Position=uMvp*vec4(aPosition,1.0);})";
        const char* fs=R"(#version 300 es
        precision highp float;
        in vec3 vNormal;in vec3 vWorld;
        uniform vec3 uColor;uniform vec3 uCamera;
        out vec4 outColor;
        void main(){vec3 n=normalize(vNormal);vec3 light=normalize(vec3(-.42,.86,.30));float diffuse=max(dot(n,light),0.0);float hemi=.48+.34*max(n.y,0.0);vec3 color=uColor*(hemi+diffuse*.48);float fog=clamp((length(vWorld-uCamera)-95.0)/190.0,0.0,.78);color=mix(color,vec3(.55,.72,.76),fog);outColor=vec4(color,1.0);})";
        GLuint vertex=Compile(GL_VERTEX_SHADER,vs),fragment=Compile(GL_FRAGMENT_SHADER,fs);
        if(!vertex||!fragment)return false;
        program_=glCreateProgram();glAttachShader(program_,vertex);glAttachShader(program_,fragment);glLinkProgram(program_);
        glDeleteShader(vertex);glDeleteShader(fragment);
        GLint linked=0;glGetProgramiv(program_,GL_LINK_STATUS,&linked);
        if(!linked){program_=0;return false;}
        mvpLocation_=glGetUniformLocation(program_,"uMvp");
        modelLocation_=glGetUniformLocation(program_,"uModel");
        colorLocation_=glGetUniformLocation(program_,"uColor");
        cameraLocation_=glGetUniformLocation(program_,"uCamera");
        BuildCube();
        glEnable(GL_DEPTH_TEST);glEnable(GL_CULL_FACE);glCullFace(GL_BACK);
        glClearColor(.55f,.72f,.76f,1.0f);
        return true;
    }

    void Resize()
    {
        EM_ASM({const c=document.getElementById('game');const dpr=Math.min(window.devicePixelRatio||1,1.5);c.width=Math.max(1,Math.floor(window.innerWidth*dpr));c.height=Math.max(1,Math.floor(window.innerHeight*dpr));});
        int width=0,height=0;emscripten_get_canvas_element_size("#game",&width,&height);
        width=std::max(width,1);height=std::max(height,1);glViewport(0,0,width,height);
        projection_=Perspective(PI/3.0f,float(width)/float(height),.1f,420.0f);
    }

    void Render(const Vec3& camera,const Vec3& target,const Player& player)
    {
        glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);glUseProgram(program_);
        Mat4 vp=Multiply(projection_,LookAt(camera,target));
        glUniform3f(cameraLocation_,camera.x,camera.y,camera.z);
        for(const auto& o:world_)Draw(o,vp);
        DrawCharacter(player,vp);
    }

    void BuildWorld()
    {
        Add(0,-.28f,0,220,.5f,220,{.43f,.57f,.43f});
        Add(0,-.02f,0,14,.12f,220,{.105f,.13f,.15f});
        Add(-9,.02f,0,3,.18f,220,{.58f,.57f,.51f});
        Add(9,.02f,0,3,.18f,220,{.58f,.57f,.51f});
        Add(0,.01f,0,.12f,.025f,220,{.86f,.75f,.52f});
        for(int z=-105;z<=105;z+=10)Add(0,.045f,float(z),.11f,.025f,4,{.83f,.78f,.63f});
        for(int side:{-1,1})
        {
            for(int z=-90;z<=90;z+=22)
            {
                Add(float(side*25),.0f,float(z),22,.12f,19,{.57f,.57f,.51f});
                if(std::abs(z)>40)Add(float(side*55),-.10f,float(z),45,.1f,24,{.76f,.66f,.49f});
            }
            for(int z=-90;z<=90;z+=18)AddPalm(float(side*13),float(z),6.2f+Random()*1.2f);
        }
        for(int bx=-3;bx<=3;bx++)for(int bz=-4;bz<=4;bz++)
        {
            if(std::abs(bx)<=1&&std::abs(bz)<=1)continue;
            float x=float(bx*25),z=float(bz*25),w=13+Random()*5,d=13+Random()*5,h=11+Random()*27;
            Color palette[]={{.76f,.68f,.54f},{.22f,.38f,.49f},{.65f,.34f,.36f},{.76f,.62f,.39f},{.79f,.81f,.76f},{.21f,.40f,.31f}};
            Color color=palette[int(Random()*6)];
            Add(x,h*.5f,z,w,h,d,color);
            Add(x,h+.12f,z,w+.25f,.22f,d+.25f,{.20f,.23f,.23f});
            int floors=int(h/3.0f);
            for(int floor=0;floor<floors;floor++)for(int side:{-1,1})for(int window=-1;window<=1;window++)
                Add(x+float(window)*w*.29f,1.2f+float(floor)*2.65f,z+float(side)*(d*.5f+.02f),w*.17f,1.05f,.04f,{.13f,.34f,.40f});
        }
    }

private:
    GLuint program_=0,vao_=0,vbo_=0;
    GLint mvpLocation_=-1,modelLocation_=-1,colorLocation_=-1,cameraLocation_=-1;
    Mat4 projection_=Mat4::Identity();
    std::vector<float> cubeVertices_;
    std::vector<Object> world_;
    uint32_t randomState_=71423;

    float Random(){randomState_=randomState_*1664525u+1013904223u;return float(randomState_)/4294967295.0f;}
    static GLuint Compile(GLenum type,const char* source)
    {
        GLuint shader=glCreateShader(type);glShaderSource(shader,1,&source,nullptr);glCompileShader(shader);
        GLint ok=0;glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
        if(!ok){glDeleteShader(shader);return 0;}return shader;
    }
    void BuildCube()
    {
        const float faces[6][4][3]={
            {{-.5f,-.5f,.5f},{.5f,-.5f,.5f},{.5f,.5f,.5f},{-.5f,.5f,.5f}},
            {{.5f,-.5f,-.5f},{-.5f,-.5f,-.5f},{-.5f,.5f,-.5f},{.5f,.5f,-.5f}},
            {{.5f,-.5f,.5f},{.5f,-.5f,-.5f},{.5f,.5f,-.5f},{.5f,.5f,.5f}},
            {{-.5f,-.5f,-.5f},{-.5f,-.5f,.5f},{-.5f,.5f,.5f},{-.5f,.5f,-.5f}},
            {{-.5f,.5f,.5f},{.5f,.5f,.5f},{.5f,.5f,-.5f},{-.5f,.5f,-.5f}},
            {{-.5f,-.5f,-.5f},{.5f,-.5f,-.5f},{.5f,-.5f,.5f},{-.5f,-.5f,.5f}}
        };
        const float normals[6][3]={{0,0,1},{0,0,-1},{1,0,0},{-1,0,0},{0,1,0},{0,-1,0}};
        const int order[6]={0,1,2,0,2,3};
        for(int f=0;f<6;f++)for(int k:order){for(int j=0;j<3;j++)cubeVertices_.push_back(faces[f][k][j]);for(int j=0;j<3;j++)cubeVertices_.push_back(normals[f][j]);}
        glGenVertexArrays(1,&vao_);glBindVertexArray(vao_);glGenBuffers(1,&vbo_);glBindBuffer(GL_ARRAY_BUFFER,vbo_);
        glBufferData(GL_ARRAY_BUFFER,GLsizeiptr(cubeVertices_.size()*sizeof(float)),cubeVertices_.data(),GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,6*sizeof(float),(void*)0);
        glEnableVertexAttribArray(1);glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,6*sizeof(float),(void*)(3*sizeof(float)));
        glBindVertexArray(0);
    }
    void Add(float x,float y,float z,float sx,float sy,float sz,Color c)
    {world_.push_back({Multiply(Translate(x,y,z),Scale(sx,sy,sz)),c});}
    void AddPalm(float x,float z,float h)
    {
        Add(x,h*.5f,z,.22f,h,.22f,{.36f,.25f,.16f});
        for(int i=0;i<7;i++){float a=float(i)*2*PI/7;Mat4 t=Multiply(Translate(x+std::cos(a)*1.05f,h+.12f,z+std::sin(a)*1.05f),Multiply(RotateY(a),Scale(1.45f,.16f,.38f)));world_.push_back({t,{.16f,.35f,.23f}});}
    }
    void Draw(const Object& o,const Mat4& vp)
    {
        Mat4 mvp=Multiply(vp,o.transform);glUniformMatrix4fv(mvpLocation_,1,GL_FALSE,mvp.v.data());
        glUniformMatrix4fv(modelLocation_,1,GL_FALSE,o.transform.v.data());glUniform3f(colorLocation_,o.color.r,o.color.g,o.color.b);
        glBindVertexArray(vao_);glDrawArrays(GL_TRIANGLES,0,36);
    }
    void DrawCharacter(const Player& p,const Mat4& vp)
    {
        float swing=std::sin(p.walkTime)*.38f;
        Mat4 root=Multiply(Translate(p.position.x,p.position.y,p.position.z),RotateY(p.yaw));
        auto part=[&](float x,float y,float z,float sx,float sy,float sz,Color c,float rx=0.0f)
        {
            Mat4 rot=Mat4::Identity();float cs=std::cos(rx),sn=std::sin(rx);rot.v[5]=cs;rot.v[6]=sn;rot.v[9]=-sn;rot.v[10]=cs;
            Object o{Multiply(root,Multiply(Translate(x,y,z),Multiply(rot,Scale(sx,sy,sz)))),c};Draw(o,vp);
        };
        part(0,1.45f,0,.52f,.72f,.30f,{.13f,.23f,.27f});
        part(0,2.02f,0,.42f,.43f,.40f,{.70f,.47f,.34f});
        part(-.16f,.68f,.02f,.22f,.72f,.25f,{.12f,.16f,.20f},swing);
        part(.16f,.68f,-.02f,.22f,.72f,.25f,{.12f,.16f,.20f},-swing);
        part(-.16f,.15f,.08f,.24f,.20f,.38f,{.07f,.08f,.09f});
        part(.16f,.15f,.08f,.24f,.20f,.38f,{.07f,.08f,.09f});
        part(-.35f,1.45f,0,.19f,.66f,.20f,{.13f,.23f,.27f},-swing*.55f);
        part(.35f,1.45f,0,.19f,.66f,.20f,{.13f,.23f,.27f},swing*.55f);
    }
};

class Game
{
public:
    bool Initialize()
    {
        EmscriptenWebGLContextAttributes attrs;emscripten_webgl_init_context_attributes(&attrs);
        attrs.alpha=EM_FALSE;attrs.depth=EM_TRUE;attrs.antialias=EM_TRUE;attrs.majorVersion=2;attrs.minorVersion=0;
        context_=emscripten_webgl_create_context("#game",&attrs);
        if(context_<=0||emscripten_webgl_make_context_current(context_)!=EMSCRIPTEN_RESULT_SUCCESS)return false;
        if(!renderer_.Initialize())return false;
        renderer_.BuildWorld();renderer_.Resize();
        emscripten_set_resize_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW,this,EM_TRUE,ResizeCallback);
        emscripten_set_keydown_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW,this,EM_TRUE,KeyCallback);
        emscripten_set_keyup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW,this,EM_TRUE,KeyCallback);
        emscripten_set_mousemove_callback(EMSCRIPTEN_EVENT_TARGET_DOCUMENT,this,EM_TRUE,MouseCallback);
        emscripten_set_click_callback("#game",this,EM_TRUE,ClickCallback);
        lastTime_=emscripten_get_now();return true;
    }
    void Frame()
    {
        double now=emscripten_get_now();float dt=std::min(float((now-lastTime_)/1000.0),.04f);lastTime_=now;
        Update(dt);
        Vec3 target=player_.position+Vec3{0,1.35f,0};
        float distance=7.8f,cp=cameraPitch_,cy=cameraYaw_;
        Vec3 camera{target.x-std::sin(cy)*std::cos(cp)*distance,target.y+2.0f+std::sin(cp)*distance,target.z+std::cos(cy)*std::cos(cp)*distance};
        renderer_.Render(camera,target,player_);
    }
private:
    Renderer renderer_;Player player_;EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context_=0;
    bool keys_[512]{};float cameraYaw_=0,cameraPitch_=.16f;double lastTime_=0;
    static EM_BOOL ResizeCallback(int,const EmscriptenUiEvent*,void* user){static_cast<Game*>(user)->renderer_.Resize();return EM_TRUE;}
    static EM_BOOL KeyCallback(int type,const EmscriptenKeyboardEvent* e,void* user)
    {
        auto* g=static_cast<Game*>(user);if(e->keyCode<512)g->keys_[e->keyCode]=(type==EMSCRIPTEN_EVENT_KEYDOWN);return EM_TRUE;
    }
    static EM_BOOL MouseCallback(int,const EmscriptenMouseEvent* e,void* user)
    {
        auto* g=static_cast<Game*>(user);EmscriptenPointerlockChangeEvent lockState{};
        if(emscripten_get_pointerlock_status(&lockState)==EMSCRIPTEN_RESULT_SUCCESS&&lockState.isActive)
        {g->cameraYaw_-=float(e->movementX)*.0022f;g->cameraPitch_=std::clamp(g->cameraPitch_+float(e->movementY)*.0018f,-.12f,.72f);}
        return EM_TRUE;
    }
    static EM_BOOL ClickCallback(int,const EmscriptenMouseEvent*,void*)
    {emscripten_request_pointerlock("#game",EM_FALSE);return EM_TRUE;}
    void Update(float dt)
    {
        float forward=float(keys_[87]||keys_[38])-float(keys_[83]||keys_[40]);
        float strafe=float(keys_[68])-float(keys_[65]);
        bool moving=forward!=0||strafe!=0;float speed=(keys_[16]?8.5f:4.6f);
        if(moving)
        {
            float len=std::sqrt(forward*forward+strafe*strafe);forward/=len;strafe/=len;
            float dx=std::sin(cameraYaw_)*forward+std::cos(cameraYaw_)*strafe;
            float dz=-std::cos(cameraYaw_)*forward+std::sin(cameraYaw_)*strafe;
            player_.position.x+=dx*speed*dt;player_.position.z+=dz*speed*dt;
            player_.yaw=std::atan2(dx,dz);player_.walkTime+=dt*(keys_[16]?13.0f:8.0f);
        }
        if(keys_[32]&&player_.grounded){player_.verticalVelocity=7.2f;player_.grounded=false;}
        player_.verticalVelocity-=18.0f*dt;player_.position.y+=player_.verticalVelocity*dt;
        if(player_.position.y<0){player_.position.y=0;player_.verticalVelocity=0;player_.grounded=true;}
    }
};

static Game* g_game=nullptr;
static void MainLoop(){if(g_game)g_game->Frame();}
}

int main()
{
    grand::g_game=new grand::Game();
    if(!grand::g_game->Initialize())
    {
        EM_ASM({const e=document.getElementById('error');e.style.display='block';e.textContent='Grand Engine не смог создать WebGL 2 контекст. Проверь поддержку WebGL 2 в браузере.';});
        return 1;
    }
    emscripten_set_main_loop(grand::MainLoop,0,1);
    return 0;
}
