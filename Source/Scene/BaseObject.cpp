#include "../Utility.h"
#include "../Display.h"
#include "../Scene.h"

// -------------------------------------------------------------------
// コンストラクタ
// -------------------------------------------------------------------
BaseObject::BaseObject(void)
{
    mPosition    = XMFLOAT3(0.0f, 0.0f, 0.0f);
    mType        = ObjectType::eNullObject;
    mProcessFlag = true;
    mDeleteFlag  = false;
}

// -------------------------------------------------------------------
// デストラクタ
// -------------------------------------------------------------------
BaseObject::~BaseObject(void)
{

}

// -------------------------------------------------------------------
// コピーコンストラクタ
// -------------------------------------------------------------------
BaseObject::BaseObject(const BaseObject& copy)
{
    mPosition    = copy.getPosition();
    mType        = copy.getType();
    mProcessFlag = copy.getProcessFlag();
    mDeleteFlag  = false;
}

// -------------------------------------------------------------------
// 代入演算子
// -------------------------------------------------------------------
const BaseObject& BaseObject::operator = (const BaseObject& copy)
{
    mPosition    = copy.getPosition();
    mType        = copy.getType();
    mProcessFlag = copy.getProcessFlag();
    mDeleteFlag  = false;

    return copy;
}
