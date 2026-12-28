#include "BasePassProcessor.h"

namespace Ant::Render
{
    bool BasePassProcessor::Submit(
        Ant::RHI::IRHIGraphicsEncoder& commandList,
        const ViewUniformData& viewUniformData,
        const ForwardLightUniformData& forwardLightUniformData,
        const MeshBatch& batch) const
    {
        if (!Bind(commandList, viewUniformData, forwardLightUniformData, batch))
            return false;
        commandList.DrawMesh(batch.m_Mesh->ToDrawMeshDesc());
        return true;
    }

    bool BasePassProcessor::Bind(
        Ant::RHI::IRHIGraphicsEncoder& commandList,
        const ViewUniformData& viewUniformData,
        const ForwardLightUniformData& forwardLightUniformData,
        const MeshBatch& batch) const
    {
        Ant::RHI::MeshUniformData uniformData;
        uniformData.m_View = viewUniformData.ToRHI();
        uniformData.m_ForwardLight = forwardLightUniformData.ToRHI();
        return BindPrepared(commandList, uniformData, batch);
    }

    bool BasePassProcessor::BindPrepared(Ant::RHI::IRHIGraphicsEncoder& commandList,
        Ant::RHI::MeshUniformData& uniformData, const MeshBatch& batch) const
    {
        if (!batch.IsValid())
            return false;
        PrimitiveUniformData primitiveUniformData = *batch.m_PrimitiveUniformData;
        Ant::RHI::MaterialBinding materialBinding;
        if (batch.m_Material != nullptr)
        {
            primitiveUniformData.m_MaterialBaseColor = batch.m_Material->m_BaseColor;
            primitiveUniformData.m_Flags |= batch.m_Material->m_Flags;
            materialBinding = batch.m_Material->m_Binding;
        }
        uniformData.m_Primitive = primitiveUniformData.ToRHI();
        commandList.SetGraphicsPipeline(Ant::RHI::GraphicsPipeline::Surface);
        commandList.SetMeshUniformData(uniformData);
        commandList.SetMaterialBinding(materialBinding);
        return true;
    }
}
