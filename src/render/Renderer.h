#pragma once
#include "core/Math.h"
#include "game/Components.h"
#include "world/TerrainMesh.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>
#include <emscripten.h>
#include <emscripten/html5.h>
#include <GLES3/gl3.h>

namespace grand {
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
} // namespace grand
