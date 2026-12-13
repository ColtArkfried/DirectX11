#include "../Common.h"
#include "../Utility.h"
#include "TextureModel.h"
using namespace Scene;

TextureModel::TextureModel(void)
{
}

TextureModel::~TextureModel(void)
{
}

void TextureModel::draw(const RenderContext& rc)
{
    // シェーダー・定数バッファ・全メッシュの描画は Model が行う
    drawMeshes(rc);
}
