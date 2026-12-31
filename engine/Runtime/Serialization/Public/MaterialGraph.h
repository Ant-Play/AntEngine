#pragma once

#include "AssetDocument.h"
#include "Misc/Result.h"
#include <array>
#include <map>
#include <string_view>

namespace Ant::Serialization
{
    // The graph compiles material parameters and texture bindings. Cooking stores
    // the resolved material, so the renderer has no graph traversal or editor data.
    enum class GraphOp
    {
        Scalar, Color, Texture, Multiply, Add, Subtract, Mix, Saturate, OneMinus, Power, Channel
    };
    enum class MaterialPin : int
    {
        BaseColor, Metallic, Roughness, Emission, AlbedoMap, NormalMap, SurfaceMap,
        NormalScale, Specular, Coat, CoatRoughness, Count
    };
    enum class GraphType { Scalar, Color, Texture };

    struct MaterialNode
    {
        int m_Id=0;
        GraphOp m_Op=GraphOp::Scalar;
        float m_X=0,m_Y=0;
        std::string m_Label;
        std::array<float,4> m_Value{.5f,.5f,.5f,1.f};
        std::array<float,3> m_Constants{0,1,.5f};
        std::array<int,3> m_Input{};
        int m_Channel=0;
        Asset::AssetReference m_Texture;
    };

    struct MaterialSignal
    {
        GraphType m_Type=GraphType::Scalar;
        std::array<float,4> m_Value{};
        Asset::AssetReference m_Texture;
    };

    struct MaterialGraph
    {
        using Signals=std::map<int,MaterialSignal>;
        static constexpr int PinCount=int(MaterialPin::Count);
        static constexpr int MaxNodes=256;
        static constexpr std::size_t MaxBytes=256*1024;
        static constexpr std::array Operations{
            GraphOp::Scalar,GraphOp::Color,GraphOp::Texture,GraphOp::Multiply,GraphOp::Add,GraphOp::Subtract,
            GraphOp::Mix,GraphOp::Saturate,GraphOp::OneMinus,GraphOp::Power,GraphOp::Channel};
        std::vector<MaterialNode> m_Nodes;
        std::array<int,PinCount> m_Pins{};
        float m_OutputX=645,m_OutputY=65;

        [[nodiscard]] static const char* Name(GraphOp op);
        [[nodiscard]] static const char* Name(MaterialPin pin);
        [[nodiscard]] static GraphType PinType(MaterialPin pin);
        [[nodiscard]] static int Inputs(GraphOp op);
        [[nodiscard]] static MaterialGraph FromMaterial(const MaterialAssetDocument& source);
        [[nodiscard]] static MaterialGraph Parse(std::string_view text);
        [[nodiscard]] std::string Serialize() const;
        [[nodiscard]] Status Evaluate(MaterialAssetDocument& target,Signals* signals=nullptr) const;
        [[nodiscard]] const MaterialNode* Find(int id) const noexcept;
        [[nodiscard]] MaterialNode* Find(int id) noexcept;
        // Target 0 denotes the surface output. Source 0 removes a connection.
        [[nodiscard]] Status Connect(int source,int target,int input);
        [[nodiscard]] int Add(GraphOp op,float x,float y);
        [[nodiscard]] bool Remove(int id);
    };
}
