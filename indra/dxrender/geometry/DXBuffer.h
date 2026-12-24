/**
 * @file DXBuffer.h
 * @brief Dynamic D3D11 vertex and index buffer
 *
 * Copyright (c) 2026 Kirstenlee Cinquetti (Lee Quick)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#pragma once
#include <d3d11.h>

// Wraps one D3D11_USAGE_DYNAMIC vertex or index buffer. DXVertexBuffer keeps
// its own CPU-side shadow copy (mMappedData/mMappedIndexData - plain heap
// memory, unrelated to any D3D11 mapping) and this class only owns the
// GPU-side resource plus the Map/Unmap bridge that pushes it - there is no
// D3D11 equivalent of a partial-range glBufferSubData on a DYNAMIC buffer
// (Map(WRITE_DISCARD) invalidates the whole resource), so upload() always
// re-uploads the full buffer; see DXVertexBuffer::flush_vbo()'s DX_RENDER
// branch for why that's correct given mMappedData is always fully populated.
class DXBuffer
{
public:
    ~DXBuffer() { destroy(); }

    bool createVertexBuffer(size_t size, const void* data);
    bool createIndexBuffer(size_t size, const void* data);
    // D3D11_BIND_CONSTANT_BUFFER factory alongside the vertex/index ones
    // above, reusing create()'s already-generic body. Used for
    // LLSphereProbes's ReflectionProbeData UBO equivalent; upload()
    // below is reused as-is for the per-frame re-upload.
    bool createConstantBuffer(size_t size, const void* data);
    void destroy();

    // Re-uploads the full buffer via Map(WRITE_DISCARD)/Unmap. `size` must
    // match the size passed to create*Buffer().
    bool upload(const void* data, size_t size);

    // S24 : writes `size` bytes at `byte_offset`. discard = Map(WRITE_DISCARD) (the buffer's earlier contents are
    // dropped, the driver hands back fresh memory); otherwise Map(WRITE_NO_OVERWRITE), which promises not to touch
    // anything the GPU may still be reading, so appending to the unused tail needs no rename.
    bool uploadRange(const void* data, size_t size, size_t byte_offset, bool discard);

    ID3D11Buffer* getBuffer() const { return mBuffer; }

private:
    bool create(size_t size, const void* data, UINT bind_flags);

    ID3D11Buffer* mBuffer = nullptr;
    // Needed by destroy() to return this buffer to the right pool bucket -
    // see DXBufferPool's comment in the .cpp for why pooling exists at all.
    size_t mSize = 0;
    UINT mBindFlags = 0;
};
