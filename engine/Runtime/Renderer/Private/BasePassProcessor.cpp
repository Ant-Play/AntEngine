#include "BasePassProcessor.h"

namespace Ant::Render
{
    bool BasePassProcessor::Submit(
        Ant::RHI::IRHIGraphicsEncoder& commandList,
        const ViewUniformData& viewUniformData,
        const ForwardLightUniformData& forwardLightUniformData,
        const MeshBatch& batch) const
    {
        if (!batch.IsValid())
        {
            return false;
        }

        Ant::RHI::MeshUniformData uniformData;
        uniformData.m_View = viewUniformData.ToRHI();
        uniformData.m_ForwardLight = forwardLightUniformData.ToRHI();
        PrimitiveUniformData primitiveUniformData = *batch.m_PrimitiveUniformData;
        Ant::RHI::MaterialBinding materialBinding;
        if (batch.m_Material != nullptr)
        {
            primitiveUniformData.m_MaterialBaseColor = batch.m_Material->m_BaseColor;
            primitiveUniformData.m_Flags |= batch.m_Material->m_Flags;
            materialBinding = batch.m_Material->m_Binding;
        }
        uniformData.m_Primitive = primitiveUniformData.ToRHI();
        const auto draw = batch.m_Mesh->ToDrawMeshDesc();
        commandList.SetGraphicsPipeline(Ant::RHI::GraphicsPipeline::Surface);
        commandList.SetMeshUniformData(uniformData);
        commandList.SetMaterialBinding(materialBinding);
        commandList.BindVertexBuffer(*draw.m_VertexBuffer, draw.m_VertexStrideInBytes, draw.m_VertexCount);
        commandList.BindIndexBuffer(*draw.m_IndexBuffer, draw.m_IndexFormat);
        commandList.DrawIndexed(draw.m_IndexCount, draw.m_StartIndex, draw.m_BaseVertex);
        return true;
    }
}
