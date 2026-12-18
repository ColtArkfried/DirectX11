#pragma once

#include "../Common.h"
#include <cstddef>
#include <memory>
#include <typeinfo>
#include <utility>

namespace Ark::Utility
{
    // -------------------------------------------------------------------
    // 同じ型のメモリをチャンク単位で確保する
    // -------------------------------------------------------------------
    class MemoryPool
    {
    public:
        // -------------------------------------------------------------------
        // 型ごとのサイズとアライメントを設定
        // -------------------------------------------------------------------
        template<typename T>
        MemoryPool(std::in_place_type_t<T>, size_t count)
            : mType(typeid(T))
            , mSize(sizeof(T))
            , mAlignment(std::align_val_t{alignof(T)})
            , mCount(count)
        {
            if(!count || count > (SIZE_MAX - (alignof(T) - 1)) / sizeof(T))
            {
                throw std::bad_array_new_length();
            }
        }

        MemoryPool(const MemoryPool&) = delete;
        MemoryPool& operator=(const MemoryPool&) = delete;

        // -------------------------------------------------------------------
        // チャンクの先頭アドレスで一括解放
        // -------------------------------------------------------------------
        ~MemoryPool(void)
        {
            for(auto* chunk : mChunks)
            {
#ifdef _DEBUG
                delete[] chunk;
#else
                ::operator delete(chunk, mAlignment);
#endif
            }

#ifdef _DEBUG
            mTotalBytes -= mBytes;
#endif
        }

        // -------------------------------------------------------------------
        // 空き領域を1つ取得
        // -------------------------------------------------------------------
        void* allocate(void)
        {
            if(mFreeBlocks.empty()) addChunk();

            void* memory = mFreeBlocks.back();
            mFreeBlocks.pop_back();
            return memory;
        }

        // -------------------------------------------------------------------
        // デストラクタを呼んだ領域をプールに戻す
        // -------------------------------------------------------------------
        void release(void* memory) noexcept
        {
            mFreeBlocks.push_back(memory);
        }

    private:
        // -------------------------------------------------------------------
        // チャンクを追加して先頭から使用できるように登録
        // -------------------------------------------------------------------
        void addChunk(void)
        {
            const size_t capacity = mSize * mCount;

            // 全領域が返却されても再確保が起きないようにする
            if(mChunks.size() >= mFreeBlocks.max_size() / mCount) throw std::bad_array_new_length();
            const size_t slots = (mChunks.size() + 1) * mCount;
            if(slots > mFreeBlocks.capacity())
            {
                mFreeBlocks.reserve((std::max)(slots, mFreeBlocks.capacity() * 2));
            }

#ifdef _DEBUG
            // NEW の先頭アドレスは解放用に保持し、整列した位置から使う
            const size_t boundary = static_cast<size_t>(mAlignment);
            const size_t bytes    = capacity + boundary - 1;
            auto chunk            = std::unique_ptr<std::byte[]>(NEW std::byte[bytes]);
            void* memory          = chunk.get();
            size_t space          = bytes;

            std::align(boundary, capacity, memory, space);
            mChunks.push_back(chunk.get());
            chunk.release();

            mBytes      += bytes;
            mTotalBytes += bytes;
#else
            const auto releaseChunk = [this](std::byte* ptr) { ::operator delete(ptr, mAlignment); };
            auto* memory = static_cast<std::byte*>(::operator new(capacity, mAlignment));
            std::unique_ptr<std::byte, decltype(releaseChunk)> chunk(memory, releaseChunk);

            mChunks.push_back(memory);
            chunk.release();
#endif

            auto* first = static_cast<std::byte*>(memory);
            for(size_t i = mCount; i > 0; --i)
            {
                mFreeBlocks.push_back(first + (i - 1) * mSize);
            }

#ifdef _DEBUG
            DUMP(L"[MemoryPool] %hs  %zu B x %zu = %zu B  確保 %zu B  型別合計 %zu B  全体 %zu B",
                mType.name(), mSize, mCount, capacity, bytes, mBytes, mTotalBytes);
#endif
        }

        const std::type_info& mType;  // 確保する型
        size_t mSize;                 // 1個のサイズ
        std::align_val_t mAlignment;  // 型のアライメント
        size_t mCount;                // チャンク内の個数

        std::vector<std::byte*> mChunks; // 確保したチャンクの先頭
        std::vector<void*> mFreeBlocks;  // 再利用できる領域

#ifdef _DEBUG
        size_t mBytes                    = 0; // この型の確保量
        inline static size_t mTotalBytes = 0; // 全プールの確保量
#endif
    };
}
