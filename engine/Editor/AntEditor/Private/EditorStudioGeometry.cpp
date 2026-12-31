#include "EditorStudioGeometry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <utility>
#include <vector>

namespace Ant::Editor::Studio
{
    namespace
    {
        using namespace Ant::Math;
        using namespace Ant::Asset;
        constexpr double Pi=std::numbers::pi;
        using Shape=Ant::SharedPtr<StaticMeshAsset>;

        struct Surface
        {
            std::vector<StaticMeshVertex> vertices;
            std::vector<std::uint32_t> triangles;

            void Cell(std::uint32_t stride)
            {
                const auto d=static_cast<std::uint32_t>(vertices.size()-1);
                const auto a=d-stride-1,b=a+1,c=d-1;
                triangles.insert(triangles.end(),{a,b,c,c,b,d});
            }

            Shape Finish()
            {
                auto mesh=Ant::MakeShared<StaticMeshAsset>(std::move(vertices),std::move(triangles));
                const auto result=mesh->Validate();
                if(!result.IsValid()) throw std::runtime_error(result.GetErrorMessage());
                return mesh;
            }
        };

        Vector4 Tangent(Vector3 vector,double hand=-1.)
        {
            return {vector.X(),vector.Y(),vector.Z(),hand};
        }
    }

    Shape BeveledBox()
    {
        constexpr double half=.73,round=.105,inside=half-round;
        constexpr unsigned segments=7;
        constexpr auto side=2*segments+2;
        const auto step=[](unsigned i){
            const auto offset=i<=segments?segments-i:i-segments-1;
            return (i<=segments?-1.:1.)*(inside+offset*round/segments);
        };
        Surface mesh;
        const Vector3 axes[]{Vector3::UnitX(),Vector3::UnitY(),Vector3::UnitZ()};
        for(int axis=0;axis<3;++axis) for(double sign:{-1.,1.})
        {
            const auto face=axes[axis]*sign;
            const auto across=axes[(axis+1)%3],up=face.Cross(across);
            for(unsigned j=0;j<side;++j) for(unsigned i=0;i<side;++i)
            {
                // Split UV seams, but give coincident edges identical rounded normals.
                const auto x=step(i),y=step(j);
                const auto core=face*inside+across*std::clamp(x,-inside,inside)+up*std::clamp(y,-inside,inside);
                const auto n=(face*half+across*x+up*y-core).Normalized();
                const auto t=(across-n*across.Dot(n)).Normalized();
                mesh.vertices.push_back({core+n*round,{.5+x/(2*half),.5-y/(2*half)},n,Tangent(t)});
                if(i && j) mesh.Cell(side);
            }
        }
        return mesh.Finish();
    }

    Shape Cylinder()
    {
        constexpr double radius=.72,half=.89,bevel=.065;
        constexpr unsigned steps=96,rounds=8;
        Surface mesh;
        for(unsigned row=0;row<2*(rounds+1);++row)
        {
            const bool upper=row>rounds;
            const auto arc=Pi*.5*((upper?row-rounds-1:row)/double(rounds)-(upper?0.:1.));
            const auto z=(upper?1.:-1.)*(half-bevel)+bevel*std::sin(arc);
            const auto r=radius-bevel+bevel*std::cos(arc);
            for(unsigned i=0;i<=steps;++i)
            {
                const auto u=double(i)/steps;
                const auto x=std::cos(u*2*Pi),y=std::sin(u*2*Pi);
                const Vector3 n{x*std::cos(arc),y*std::cos(arc),std::sin(arc)};
                mesh.vertices.push_back({{x*r,y*r,z},{u,.5-z/(2*half)},n,{-y,x,0,-1}});
                if(row && i) mesh.Cell(steps+1);
            }
        }
        for(double sign:{-1.,1.})
        {
            const auto center=std::uint32_t(mesh.vertices.size());
            const auto n=Vector3::UnitZ()*sign;
            const Vector4 tangent{1.,0.,0.,-sign};
            constexpr auto r=radius-bevel;
            mesh.vertices.push_back({{0,0,half*sign},{.5,.5},n,tangent});
            for(unsigned i=0;i<=steps;++i)
            {
                const auto theta=i*2*Pi/steps;
                const auto x=std::cos(theta),y=std::sin(theta)*sign;
                mesh.vertices.push_back({{r*x,r*y,half*sign},{.5+.5*x,.5-.5*y},n,tangent});
                if(i) mesh.triangles.insert(mesh.triangles.end(),{center,center+i,center+i+1});
            }
        }
        return mesh.Finish();
    }

    Shape Plane()
    {
        // An upright card faces the default studio camera. Split both faces
        // so texture orientation remains readable after a half turn.
        Surface mesh;
        const double yaw=-35.*Pi/180.;
        for(double sign:{-1.,1.})
        {
            const auto n=Vector3(std::cos(yaw),std::sin(yaw),0)*sign;
            const auto across=Vector3::UnitZ().Cross(n);
            for(int y=0;y<2;++y) for(int x=0;x<2;++x)
            {
                const auto p=across*((x-.5)*1.83)+Vector3::UnitZ()*((y-.5)*1.83)+n*.0005;
                mesh.vertices.push_back({p,{double(x),1.-double(y)},n,Tangent(across)});
                if(x && y) mesh.Cell(2);
            }
        }
        return mesh.Finish();
    }
}
