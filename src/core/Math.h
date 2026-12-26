#pragma once
#include <array>
#include <cmath>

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
} // namespace grand
