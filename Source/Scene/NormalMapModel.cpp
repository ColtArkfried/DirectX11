#include "../Common.h"
#include "../Utility.h"
#include "NormalMapModel.h"
using namespace Scene;

NormalMapModel::NormalMapModel(void)
{
}

NormalMapModel::~NormalMapModel(void)
{
}

void NormalMapModel::draw(const RenderContext& rc)
{
    // シェーダー・定数バッファ・全メッシュの描画は Model が行う
    drawMeshes(rc);
}
