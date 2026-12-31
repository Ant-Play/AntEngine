#include "MaterialGraph.h"

#include "Serialization/Json.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>
#include <utility>

namespace Ant::Serialization
{
    namespace
    {
        using Op=GraphOp;
        using Pin=MaterialPin;
        using Type=GraphType;
        using Signal=MaterialSignal;
        using Json::Value;
        using Json::ValueType;

        void Require(bool condition,const std::string& message)
        {
            if(!condition) throw std::runtime_error("Material graph: "+message);
        }

        Signal Scalar(float value)
        {
            return {Type::Scalar,{value,value,value,value},{}};
        }

        void Apply(MaterialAssetDocument& doc,Pin pin,const Signal& signal)
        {
            const auto& c=signal.m_Value;
            auto& surface=doc.m_Surface;
            const auto unit=[](float n){return std::clamp(n,0.f,1.f);};
            switch(pin)
            {
            case Pin::BaseColor:doc.m_BaseColor={unit(c[0]),unit(c[1]),unit(c[2]),
                signal.m_Type==Type::Scalar?1.f:unit(c[3])};break;
            case Pin::Metallic:surface.m_Metallic=unit(c[0]);break;
            case Pin::Roughness:surface.m_Roughness=unit(c[0]);break;
            case Pin::Emission:surface.m_Emissive={std::max(0.f,c[0]),std::max(0.f,c[1]),std::max(0.f,c[2]),1};break;
            case Pin::AlbedoMap:doc.m_AlbedoTexture=signal.m_Texture;break;
            case Pin::NormalMap:doc.m_NormalTexture=signal.m_Texture;break;
            case Pin::SurfaceMap:doc.m_OrmTexture=signal.m_Texture;break;
            case Pin::NormalScale:surface.m_NormalScale=std::clamp(c[0],0.f,4.f);break;
            case Pin::Specular:surface.m_SpecularFactor=unit(c[0]);break;
            case Pin::Coat:surface.m_ClearcoatFactor=unit(c[0]);break;
            case Pin::CoatRoughness:surface.m_ClearcoatRoughness=unit(c[0]);break;
            default:break;
            }
        }

        struct Compiler
        {
            std::map<int,const MaterialNode*> nodes;
            std::set<int> busy;
            MaterialGraph::Signals values;

            Signal Eval(int id)
            {
                if(auto it=values.find(id);it!=values.end()) return it->second;
                const auto found=nodes.find(id);
                Require(found!=nodes.end(),"missing source node "+std::to_string(id));
                Require(busy.insert(id).second,"a wire would create a cycle");
                const auto& node=*found->second;
                const auto op=node.m_Op;
                Signal out;
                if(op==Op::Color) out={Type::Color,node.m_Value,{}};
                else if(op==Op::Scalar) out=Scalar(node.m_Value[0]);
                else if(op==Op::Texture) out={Type::Texture,{},node.m_Texture};
                else
                {
                    std::array<Signal,3> in{};
                    const int count=MaterialGraph::Inputs(op);
                    bool hasColor=false;
                    for(int i=0;i<count;++i)
                    {
                        in[i]=node.m_Input[i]?Eval(node.m_Input[i]):Scalar(node.m_Constants[i]);
                        Require(in[i].m_Type!=Type::Texture,"wire a texture directly into a texture slot");
                        hasColor|=in[i].m_Type==Type::Color;
                    }
                    Require(op!=Op::Mix || in[2].m_Type==Type::Scalar,"Mix needs a scalar factor");
                    Require(op!=Op::Power || in[1].m_Type==Type::Scalar,"Power needs a scalar exponent");
                    if(op==Op::Channel)
                    {
                        Require(!node.m_Input[0] || in[0].m_Type==Type::Color,"Channel needs a color input");
                        out=Scalar(in[0].m_Value[node.m_Channel]);
                    }
                    else
                    {
                        out.m_Type=hasColor?Type::Color:Type::Scalar;
                        for(int i=0;i<4;++i)
                        {
                            const float a=in[0].m_Value[i],b=in[1].m_Value[i],t=in[2].m_Value[i];
                            auto& v=out.m_Value[i];
                            switch(op)
                            {
                            case Op::Add:v=a+b;break;
                            case Op::Multiply:v=a*b;break;
                            case Op::Subtract:v=a-b;break;
                            case Op::OneMinus:v=1-a;break;
                            case Op::Mix:v=std::lerp(a,b,std::clamp(t,0.f,1.f));break;
                            case Op::Power:v=std::pow(std::max(0.f,a),b);break;
                            case Op::Saturate:v=std::clamp(a,0.f,1.f);break;
                            default:throw std::runtime_error("Unsupported operation");
                            }
                            Require(std::isfinite(v),"operation produced a non-finite result");
                        }
                    }
                }
                busy.erase(id);
                values.emplace(id,out);
                return out;
            }
        };

        void Coordinate(float f)
        {
            Require(std::isfinite(f) && std::abs(f)<=100000.f,"node position outside canvas range");
        }

        template<std::size_t N> Value Numbers(const std::array<float,N>& data)
        {
            Value::Array list;
            for(auto n:data) list.push_back(Value::FromFloat(n));
            return Value::FromArray(std::move(list));
        }

        template<std::size_t N> Value Wires(const std::array<int,N>& ids)
        {
            Value::Array list;
            for(auto n:ids) list.push_back(Value::FromInt64(n));
            return Value::FromArray(std::move(list));
        }

        const Value& Field(const Value& object,const char* key,ValueType expected)
        {
            Require(object.GetType()==ValueType::Object,"expected object");
            const auto it=object.GetObject().find(key);
            Require(it!=object.GetObject().end() && it->second.GetType()==expected,
                    std::string("missing or invalid ")+key);
            return it->second;
        }

        int PositiveOrZero(const Value& v)
        {
            const auto n=v.ReadInt();
            Require(n && n.GetValue()>=0 && n.GetValue()<=10000000,"expected a non-negative integer");
            return static_cast<int>(n.GetValue());
        }

        template<std::size_t N> void ReadArray(const Value& v,std::array<float,N>& target)
        {
            Require(v.GetArray().size()==N,"invalid vector length");
            for(std::size_t i=0;i<N;++i)
            {
                const auto& n=v.GetArray()[i];
                if(n.GetType()==ValueType::Number) target[i]=float(n.GetNumber());
                else if(n.GetType()==ValueType::Integer) target[i]=float(n.GetInteger());
                else if(n.GetType()==ValueType::UnsignedInteger) target[i]=float(n.GetUnsignedInteger());
                else throw std::runtime_error("Expected numeric graph values");
                Require(std::isfinite(target[i]),"non-finite vector element");
            }
        }

        template<std::size_t N> void ReadArray(const Value& v,std::array<int,N>& target)
        {
            Require(v.GetArray().size()==N,"invalid pin count");
            for(std::size_t i=0;i<N;++i) target[i]=PositiveOrZero(v.GetArray()[i]);
        }
    }

    const char* MaterialGraph::Name(GraphOp op)
    {
        constexpr const char* labels[]={"Scalar","Color","Texture","Multiply","Add","Subtract","Mix",
                                        "Saturate","One Minus","Power","Channel"};
        const auto i=static_cast<unsigned>(op);
        return i<std::size(labels)?labels[i]:"Unknown";
    }

    const char* MaterialGraph::Name(MaterialPin pin)
    {
        constexpr const char* labels[]={"Base color","Metallic","Roughness","Emission","Albedo map","Normal map",
                                        "ORM map","Normal strength","Specular","Clear coat","Coat roughness"};
        const auto i=static_cast<unsigned>(pin);
        return i<std::size(labels)?labels[i]:"Unknown";
    }

    GraphType MaterialGraph::PinType(MaterialPin pin)
    {
        switch(pin)
        {
        case Pin::AlbedoMap:case Pin::NormalMap:case Pin::SurfaceMap:return Type::Texture;
        case Pin::BaseColor:case Pin::Emission:return Type::Color;
        default:return Type::Scalar;
        }
    }

    int MaterialGraph::Inputs(GraphOp op)
    {
        switch(op)
        {
        case Op::Scalar:case Op::Color:case Op::Texture:return 0;
        case Op::Channel:case Op::OneMinus:case Op::Saturate:return 1;
        case Op::Mix:return 3;
        default:return 2;
        }
    }

    const MaterialNode* MaterialGraph::Find(int id) const noexcept
    {
        const auto node=std::ranges::find(m_Nodes,id,&MaterialNode::m_Id);
        return node==m_Nodes.end()?nullptr:&*node;
    }

    MaterialNode* MaterialGraph::Find(int id) noexcept
    {
        const auto node=std::ranges::find(m_Nodes,id,&MaterialNode::m_Id);
        return node==m_Nodes.end()?nullptr:&*node;
    }

    int MaterialGraph::Add(GraphOp op,float x,float y)
    {
        if(m_Nodes.size()>=MaxNodes || !std::isfinite(x+y)) return 0;
        int next=1;
        while(Find(next)) ++next;
        MaterialNode node;
        node.m_Id=next;
        node.m_Op=op;
        node.m_X=x;
        node.m_Y=y;
        m_Nodes.push_back(std::move(node));
        return next;
    }

    bool MaterialGraph::Remove(int id)
    {
        if(!id || !std::erase_if(m_Nodes,[&](const auto& n){return n.m_Id==id;})) return false;
        for(auto& n:m_Nodes) std::ranges::replace(n.m_Input,id,0);
        std::ranges::replace(m_Pins,id,0);
        return true;
    }

    Status MaterialGraph::Connect(int source,int target,int input)
    {
        auto* node=Find(target);
        if((source && !Find(source)) || (target && !node) ||
           input<0 || input>=(node?Inputs(node->m_Op):PinCount))
            return Status::Failure("Invalid node or connection");
        int& pin=node?node->m_Input[input]:m_Pins[input];
        auto previous=std::exchange(pin,source);
        MaterialAssetDocument check;
        const auto result=Evaluate(check);
        if(!result) pin=previous;
        return result;
    }

    Status MaterialGraph::Evaluate(MaterialAssetDocument& target,Signals* signals) const
    {
        try
        {
            Require(!target.m_Parent.IsValid(),"edit the parent graph, or use instance overrides");
            Coordinate(m_OutputX);Coordinate(m_OutputY);
            Require(m_Nodes.size()<=MaxNodes,"too many nodes");
            Compiler compiler;
            for(const auto& node:m_Nodes)
            {
                Require(node.m_Id>0 && node.m_Id<=10000000 && compiler.nodes.emplace(node.m_Id,&node).second,
                        "duplicate or invalid node ID");
                Require(std::ranges::find(Operations,node.m_Op)!=Operations.end(),"unknown operation");
                Require(node.m_Channel>=0 && node.m_Channel<=3,"invalid channel");
                Require(node.m_Label.size()<=128 && std::ranges::none_of(node.m_Label,[](unsigned char c){return c<32;}),
                        "invalid parameter label");
                Coordinate(node.m_X);Coordinate(node.m_Y);
                for(auto f:node.m_Value) Require(std::isfinite(f),"invalid parameter value");
                for(auto f:node.m_Constants) Require(std::isfinite(f),"invalid default value");
                for(int i=Inputs(node.m_Op);i<3;++i) Require(!node.m_Input[i],"unused pin cannot have a wire");
                if(node.m_Texture!=Asset::AssetReference{})
                    Require(node.m_Op==Op::Texture && node.m_Texture.IsValid() &&
                            (node.m_Texture.GetTypeHint()==Asset::AssetType::Unknown ||
                             node.m_Texture.GetTypeHint()==Asset::AssetType::Texture),"invalid texture binding");
            }
            for(const auto& node:m_Nodes) compiler.Eval(node.m_Id);
            auto output=target;
            for(int i=0;i<PinCount;++i)
            {
                if(!m_Pins[i]) continue;
                const auto pin=Pin(i);
                const auto signal=compiler.Eval(m_Pins[i]);
                const auto type=PinType(pin);
                Require(signal.m_Type==type || (type==Type::Color && signal.m_Type==Type::Scalar),
                        std::string("incompatible input for ")+Name(pin));
                Apply(output,pin,signal);
            }
            if(signals) *signals=std::move(compiler.values);
            target=std::move(output);
            return Status::Success();
        }
        catch(const std::exception& error){return Status::Failure(error.what());}
    }

    MaterialGraph MaterialGraph::FromMaterial(const MaterialAssetDocument& source)
    {
        MaterialGraph graph;
        graph.m_OutputX=654;graph.m_OutputY=81;
        const auto input=[&](Pin pin,Op op,float x,float y)->MaterialNode&{
            const auto id=graph.Add(op,x,y);
            auto& node=*graph.Find(id);
            graph.m_Pins[int(pin)]=id;
            node.m_Label=Name(pin);
            return node;
        };
        const auto& base=source.m_BaseColor;
        const auto& s=source.m_Surface;
        input(Pin::BaseColor,Op::Color,25,24).m_Value={base.R(),base.G(),base.B(),base.A()};
        input(Pin::Metallic,Op::Scalar,25,144).m_Value[0]=s.m_Metallic;
        input(Pin::Roughness,Op::Scalar,25,244).m_Value[0]=s.m_Roughness;
        const auto& light=s.m_Emissive;
        if(light.R()!=0 || light.G()!=0 || light.B()!=0)
            input(Pin::Emission,Op::Color,25,344).m_Value={light.R(),light.G(),light.B(),1};
        float y=220;
        const auto map=[&](Pin pin,const Asset::AssetReference& texture){
            if(!texture.IsValid()) return;
            input(pin,Op::Texture,332,y).m_Texture=texture;
            y+=119;
        };
        map(Pin::AlbedoMap,source.m_AlbedoTexture);
        map(Pin::NormalMap,source.m_NormalTexture);
        map(Pin::SurfaceMap,source.m_OrmTexture);
        y=(light.R()!=0 || light.G()!=0 || light.B()!=0)?482.f:444.f;
        auto add=[&](Pin p,float v){
            input(p,Op::Scalar,25,y).m_Value[0]=v;
            y+=104;
        };
        if(source.m_NormalTexture.IsValid() || s.m_NormalScale!=1) add(Pin::NormalScale,s.m_NormalScale);
        if(s.m_SpecularFactor!=1) add(Pin::Specular,s.m_SpecularFactor);
        if(s.m_ClearcoatFactor!=0) add(Pin::Coat,s.m_ClearcoatFactor);
        if(s.m_ClearcoatRoughness!=0) add(Pin::CoatRoughness,s.m_ClearcoatRoughness);
        return graph;
    }

    std::string MaterialGraph::Serialize() const
    {
        MaterialAssetDocument scratch;
        if(auto status=Evaluate(scratch);!status) throw std::runtime_error(status.GetError());
        Value::Array nodes;
        for(const auto& node:m_Nodes)
        {
            Value::Object fields{
                {"Id",Value::FromInt64(node.m_Id)},{"Type",Value::FromString(Name(node.m_Op))},
                {"Label",Value::FromString(node.m_Label)},{"Position",Numbers(std::array{node.m_X,node.m_Y})},
                {"Inputs",Wires(node.m_Input)},{"Defaults",Numbers(node.m_Constants)},
                {"Value",Numbers(node.m_Value)},{"Channel",Value::FromInt64(node.m_Channel)}};
            if(node.m_Texture.IsValid()) fields.emplace("Texture",Value::FromString(node.m_Texture.ToSerializedString()));
            nodes.push_back(Value::FromObject(std::move(fields)));
        }
        auto text=Json::Write(Value::FromObject({
            {"Version",Value::FromInt64(1)},{"Nodes",Value::FromArray(std::move(nodes))},
            {"Output",Numbers(std::array{m_OutputX,m_OutputY})},{"Pins",Wires(m_Pins)}}),false);
        Require(text.size()<=MaxBytes,"document is larger than 256 KiB");
        return text;
    }

    MaterialGraph MaterialGraph::Parse(std::string_view text)
    {
        Require(text.size()<=MaxBytes,"document is larger than 256 KiB");
        auto parsed=Json::Parse(text,"Material graph");
        Require(parsed.HasValue(),"invalid graph JSON");
        const auto& root=parsed.GetValue();
        Require(root.GetType()==ValueType::Object && root.GetObject().contains("Version") &&
                PositiveOrZero(root.GetObject().at("Version"))==1,"unsupported version");
        MaterialGraph graph;
        std::array<float,2> position{};
        ReadArray(Field(root,"Output",ValueType::Array),position);
        graph.m_OutputX=position[0];graph.m_OutputY=position[1];
        ReadArray(Field(root,"Pins",ValueType::Array),graph.m_Pins);
        const auto& list=Field(root,"Nodes",ValueType::Array).GetArray();
        Require(list.size()<=MaxNodes,"too many nodes");
        for(const auto& entry:list)
        {
            MaterialNode node;
            const auto& op=Field(entry,"Type",ValueType::String).GetString();
            const auto type=std::ranges::find_if(Operations,[&](auto item){return op==Name(item);});
            Require(type!=Operations.end(),"unknown node type");
            node.m_Op=*type;
            const auto& fields=entry.GetObject();
            Require(fields.contains("Id") && fields.contains("Channel"),"missing node information");
            node.m_Id=PositiveOrZero(fields.at("Id"));
            node.m_Label=Field(entry,"Label",ValueType::String).GetString();
            ReadArray(Field(entry,"Position",ValueType::Array),position);
            node.m_X=position[0];node.m_Y=position[1];
            ReadArray(Field(entry,"Inputs",ValueType::Array),node.m_Input);
            ReadArray(Field(entry,"Defaults",ValueType::Array),node.m_Constants);
            ReadArray(Field(entry,"Value",ValueType::Array),node.m_Value);
            node.m_Channel=PositiveOrZero(fields.at("Channel"));
            if(fields.contains("Texture"))
            {
                const auto ref=Asset::AssetReference::Parse(Field(entry,"Texture",ValueType::String).GetString());
                Require(ref && ref.GetValue().IsValid(),"bad texture reference");
                node.m_Texture=ref.GetValue();
            }
            graph.m_Nodes.push_back(std::move(node));
        }
        MaterialAssetDocument scratch;
        if(auto status=graph.Evaluate(scratch);!status) throw std::runtime_error(status.GetError());
        return graph;
    }
}
