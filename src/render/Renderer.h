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
        // Vice City-inspired urban district: a connected street grid, broad
        // boulevard, pedestrian crossings, planted sidewalks and varied blocks.
        // The layout is original to Grand City and is not a 1:1 map copy.
        Add(0,-.045f,0,220,.08f,220,{.30f,.40f,.28f});

        // Five north-south streets, with a wider central boulevard.
        for(int road=-2;road<=2;++road){
            const float x=float(road)*40.0f;
            const float width=road==0?16.0f:10.0f;
            Add(x,-.012f,0,width,.10f,220,{.105f,.12f,.13f});
            Add(x-width*.5f-2.0f,.015f,0,4,.16f,220,{.61f,.58f,.50f});
            Add(x+width*.5f+2.0f,.015f,0,4,.16f,220,{.61f,.58f,.50f});
            // Dashed lane dividers and edge lines.
            for(int z=-105;z<=105;z+=12){
                Add(x,.052f,float(z),.10f,.018f,5.2f,{.88f,.82f,.66f});
            }
            Add(x-width*.5f+.35f,.048f,0,.10f,.02f,220,{.78f,.75f,.66f});
            Add(x+width*.5f-.35f,.048f,0,.10f,.02f,220,{.78f,.75f,.66f});
        }

        // East-west streets connect the blocks into a navigable urban grid.
        for(int road=-2;road<=2;++road){
            const float z=float(road)*40.0f;
            Add(0,-.006f,z,220,.10f,road==0?16.0f:10.0f,{.105f,.12f,.13f});
            Add(0,.020f,z-(road==0?10.0f:7.0f),220,.15f,3.0f,{.61f,.58f,.50f});
            Add(0,.020f,z+(road==0?10.0f:7.0f),220,.15f,3.0f,{.61f,.58f,.50f});
            for(int x=-100;x<=100;x+=12){
                Add(float(x),.052f,z,.10f,.018f,5.2f,{.88f,.82f,.66f});
            }
        }

        // Crosswalks at the principal intersections.
        for(int ix=-2;ix<=2;++ix){
            for(int iz=-2;iz<=2;++iz){
                const float cx=float(ix)*40.0f,cz=float(iz)*40.0f;
                for(int stripe=-4;stripe<=4;++stripe){
                    Add(cx+float(stripe)*1.15f,.075f,cz-10.5f,.62f,.025f,2.2f,{.84f,.83f,.76f});
                    Add(cx+float(stripe)*1.15f,.075f,cz+10.5f,.62f,.025f,2.2f,{.84f,.83f,.76f});
                    Add(cx-10.5f,.075f,cz+float(stripe)*1.15f,2.2f,.025f,.62f,{.84f,.83f,.76f});
                    Add(cx+10.5f,.075f,cz+float(stripe)*1.15f,2.2f,.025f,.62f,{.84f,.83f,.76f});
                }
            }
        }

        // Distinct low-rise, mid-rise and taller Art-Deco / coastal buildings.
        const Color palette[]={
            {.78f,.70f,.57f},{.88f,.82f,.68f},{.62f,.72f,.72f},
            {.72f,.43f,.35f},{.77f,.62f,.43f},{.80f,.82f,.77f},
            {.36f,.53f,.57f},{.69f,.73f,.67f},{.85f,.76f,.67f}
        };
        int buildingNumber=0;
        for(int ix=-2;ix<=2;++ix){
            for(int iz=-2;iz<=2;++iz){
                for(int sx:{-1,1}){
                    for(int sz:{-1,1}){
                        const float x=float(ix)*40.0f+float(sx)*20.0f;
                        const float z=float(iz)*40.0f+float(sz)*20.0f;
                        const float w=12.0f+Random()*3.0f;
                        const float d=12.0f+Random()*3.0f;
                        float h=10.0f+Random()*20.0f;
                        if(buildingNumber%11==0)h=34.0f+Random()*12.0f;
                        if(buildingNumber%7==0)h=7.5f+Random()*3.0f;
                        const Color color=palette[(buildingNumber*5+int(Random()*8))%9];
                        AddArtDecoBuilding(x,z,w,d,h,color,buildingBoxes,buildingNumber);
                        ++buildingNumber;
                    }
                }
            }
        }

        // Palm-lined promenades, planted medians and street furniture.
        for(int road=-2;road<=2;++road){
            const float x=float(road)*40.0f;
            for(int z=-96;z<=96;z+=16){
                if(std::abs(z%40)<12)continue;
                const float sideX=x+(road==0?11.5f:8.5f);
                AddPalm(sideX,float(z),6.0f+Random()*1.8f);
                buildingBoxes.push_back({sideX-.45f,sideX+.45f,float(z)-.45f,float(z)+.45f});
                AddStreetLamp(sideX+(sideX>x?1.5f:-1.5f),float(z)+4.0f);
            }
        }

        // Small pocket plazas at selected intersections.
        for(int side:{-1,1}){
            Add(float(side)*20.0f,.04f,-20.0f,13.0f,.12f,13.0f,{.57f,.55f,.46f});
            AddPalm(float(side)*20.0f,-20.0f,7.2f);
            Add(float(side)*20.0f,.13f,-20.0f,2.4f,.18f,2.4f,{.28f,.38f,.31f});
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
    void AddArtDecoBuilding(float x,float z,float w,float d,float h,Color color,
                            std::vector<Box>& buildingBoxes,int variant){
        // Main shell and recessed-looking dark plinth.
        Add(x,h*.5f,z,w,h,d,color);
        buildingBoxes.push_back({x-w*.5f-.35f,x+w*.5f+.35f,z-d*.5f-.35f,z+d*.5f+.35f});
        Add(x,.42f,z,w+.22f,.84f,d+.22f,{.47f,.43f,.36f});

        const int floors=std::max(2,int(h/3.15f));
        const float front=z+d*.5f+.045f;
        const float rear=z-d*.5f-.045f;
        const float sideLeft=x-w*.5f-.045f;
        const float sideRight=x+w*.5f+.045f;

        // Continuous horizontal floor bands and vertical facade pilasters.
        for(int floor=1;floor<floors;++floor){
            const float y=float(floor)*h/float(floors);
            Add(x,y,z,w+.28f,.13f,d+.28f,{.88f,.79f,.65f});
        }
        for(float px:{x-w*.43f,x+w*.43f}){
            Add(px,h*.51f,front,.20f,h*.98f,.16f,{.91f,.82f,.68f});
            Add(px,h*.51f,rear,.20f,h*.98f,.16f,{.91f,.82f,.68f});
        }
        for(float pz:{z-d*.42f,z+d*.42f}){
            Add(sideLeft,h*.51f,pz,.16f,h*.98f,.20f,{.91f,.82f,.68f});
            Add(sideRight,h*.51f,pz,.16f,h*.98f,.20f,{.91f,.82f,.68f});
        }

        // Repeated tall windows on all four elevations.
        const int columns=3;
        for(int floor=0;floor<floors;++floor){
            const float y=.95f+(float(floor)+.5f)*(h-.9f)/float(floors);
            for(int col=0;col<columns;++col){
                const float offset=(float(col)-1.0f)*w*.29f;
                const float ww=w*.18f;
                const float wh=std::max(.85f,h/float(floors)*.55f);
                const Color glass=(variant%4==0)?Color{.12f,.29f,.34f}:Color{.16f,.34f,.39f};
                Add(x+offset,y,front,ww,wh,.055f,glass);
                Add(x+offset,y,rear,ww,wh,.055f,glass);
                Add(sideLeft,y,z+offset*(d/w),.055f,wh,d*.18f,glass);
                Add(sideRight,y,z+offset*(d/w),.055f,wh,d*.18f,glass);
                // Thin pale lintels and sills catch the sunlight.
                Add(x+offset,y-wh*.56f,front,ww+.12f,.09f,.10f,{.91f,.84f,.71f});
                Add(x+offset,y-wh*.56f,rear,ww+.12f,.09f,.10f,{.91f,.84f,.71f});
            }
            // Balconies on selected buildings, with projecting slab and rails.
            if(variant%3==0&&floor>0&&floor<floors-1){
                Add(x,y-.12f,front+.48f,w*.78f,.12f,.92f,{.83f,.76f,.64f});
                Add(x,y+.22f,front+.88f,w*.78f,.10f,.09f,{.90f,.86f,.76f});
                for(int rail=-2;rail<=2;++rail){
                    Add(x+float(rail)*w*.16f,y+.08f,front+.88f,.055f,.30f,.055f,{.84f,.82f,.73f});
                }
            }
        }

        // Storefront glazing and fabric awnings at street level.
        Add(x,.92f,front+.035f,w*.78f,1.45f,.07f,{.10f,.23f,.27f});
        Add(x,1.72f,front+.18f,w*.94f,.20f,.48f,
            (variant%2==0)?Color{.76f,.27f,.20f}:Color{.19f,.39f,.43f});

        // Stepped roofline, parapet and rooftop equipment.
        Add(x,h+.20f,z,w+.65f,.34f,d+.65f,{.86f,.79f,.67f});
        Add(x,h+.48f,z,w*.78f,.22f,d*.78f,{.72f,.68f,.58f});
        Add(x-w*.28f,h+.85f,z-d*.12f,w*.22f,.72f,d*.24f,{.79f,.73f,.63f});
        Add(x+w*.25f,h+.65f,z+d*.18f,w*.18f,.42f,d*.20f,{.67f,.65f,.58f});
        if(variant%4==1){
            Add(x,h+1.25f,z,w*.32f,.16f,d*.32f,{.88f,.82f,.70f});
        }
    }

    void AddStreetLamp(float x,float z){
        Add(x,2.45f,z,.12f,4.9f,.12f,{.17f,.19f,.18f});
        Add(x+.52f,4.78f,z,.95f,.10f,.12f,{.19f,.21f,.20f});
        Add(x+.94f,4.68f,z,.34f,.20f,.30f,{.91f,.82f,.60f});
    }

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
