#include "BasePassProcessor.h"

namespace Ant::Render
{
    bool BasePassProcessor::Submit(
        Ant::RHI::IRHICommandList& commandList,
        const ViewUniformData& viewUniformData,
        const MeshBatch& batch) const
    {
        if (!batch.IsValid())
        {
            return false;
        }

        Ant::RHI::MeshUniformData uniformData;
        uniformData.m_View = viewUniformData.ToRHI();
        PrimitiveUniformData primitiveUniformData = *batch.m_PrimitiveUniformData;
        if (batch.m_Material != nullptr)
        {
            primitiveUniformData.m_MaterialBaseColor = batch.m_Material->m_BaseColor;
        }
        uniformData.m_Primitive = primitiveUniformData.ToRHI();
        commandList.SetMeshUniformData(uniformData);
        commandList.DrawMesh(batch.m_Mesh->ToDrawMeshDesc());
        return true;
    }
}
