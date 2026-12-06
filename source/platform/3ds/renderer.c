#include "renderer.h"
#include "core/animacion/mask_math.h"
#include "core/animacion/radial_fill.h"
#include "core/partidas/thumbnail.h"
#include "content/story_texture_sizes.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define MAX_QUADS 2048u
#define VERTICES_PER_QUAD 6u

extern const unsigned char fade_shbin[];
extern const unsigned int fade_shbin_size;

typedef struct {
    float x, y, z;
    float u0, v0;
    float u1, v1;
} Vertex;

static DVLB_s *shader;
static shaderProgram_s program;
static bool programReady;
static int projectionLocation;
static Vertex *vertices;
static unsigned usedVertices;
static unsigned batchStart;
static const RenderTexture *batchA;
static const RenderTexture *batchB;
static u32 batchColor;
static unsigned batchMix;
static float batchOpacity;
static bool batchReady;
static bool imageMode;
static bool productMode;

static float unit(float value)
{
    return value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
}

static void imageEnvironment(bool product)
{
    for (int i = 0; i < 6; ++i)
        C3D_TexEnvInit(C3D_GetTexEnv(i));
    
    C3D_TexEnv *env = C3D_GetTexEnv(0);
    C3D_TexEnvSrc(env, C3D_Both, GPU_TEXTURE1, GPU_TEXTURE0, GPU_CONSTANT);
    C3D_TexEnvFunc(env, C3D_Both, product ? GPU_MODULATE : GPU_INTERPOLATE);
    env = C3D_GetTexEnv(1);
    C3D_TexEnvSrc(env, C3D_Both, GPU_PREVIOUS, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
    C3D_TexEnvFunc(env, C3D_Both, GPU_MODULATE);
    imageMode = true;
    productMode = product;
}

bool rendererInit(void)
{
    shader = DVLB_ParseFile((u32 *)fade_shbin, fade_shbin_size);
    if (!shader || !shader->numDVLE)
        goto fail;
    if (R_FAILED(shaderProgramInit(&program)))
        goto fail;
    programReady = true;
    if (R_FAILED(shaderProgramSetVsh(&program, &shader->DVLE[0])))
        goto fail;
    projectionLocation = shaderInstanceGetUniformLocation(program.vertexShader, "projection");
    if (projectionLocation < 0)
        goto fail;
    vertices = linearAlloc(MAX_QUADS * VERTICES_PER_QUAD * sizeof(*vertices));
    if (!vertices)
        goto fail;

    C3D_AttrInfo *attributes = C3D_GetAttrInfo();
    AttrInfo_Init(attributes);
    AttrInfo_AddLoader(attributes, 0, GPU_FLOAT, 3);
    AttrInfo_AddLoader(attributes, 1, GPU_FLOAT, 2);
    AttrInfo_AddLoader(attributes, 2, GPU_FLOAT, 2);
    AttrInfo_AddFixed(attributes, 3);

    C3D_BufInfo *buffers = C3D_GetBufInfo();
    BufInfo_Init(buffers);
    if (BufInfo_Add(buffers, vertices, sizeof(*vertices), 3, 0x210) < 0)
        goto fail;

    C3D_CullFace(GPU_CULL_NONE);
    C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
    C3D_AlphaTest(false, GPU_ALWAYS, 0);
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD,
                  GPU_ONE, GPU_ONE_MINUS_SRC_ALPHA,
                  GPU_ONE, GPU_ONE_MINUS_SRC_ALPHA);

    imageEnvironment(false);
    return true;

fail:
    rendererShutdown();
    return false;
}

void rendererShutdown(void)
{
    if (vertices)
        linearFree(vertices);
    vertices = NULL;
    if (programReady)
        shaderProgramFree(&program);
    programReady = false;
    if (shader)
        DVLB_Free(shader);
    shader = NULL;
    batchReady = false;
    imageMode = false;
}

static void (*loadService)(void);

void rendererSetLoadService(void (*service)(void)) { loadService = service; }

static ssize_t textureRead(void *input, void *buffer, size_t size)
{
    FILE *stream = input;
    unsigned char *destination = buffer;
    size_t read = 0;
    while (read < size) {
        const size_t count = size-read < 16384 ? size-read : 16384;
        if (loadService) loadService();
        const size_t received = fread(destination+read,1,count,stream);
        read += received;
        if (received != count) break;
    }
    if (loadService) loadService();
    return ferror(stream) ? -1 : (ssize_t)read;
}

static bool finishTextureLoad(RenderTexture *texture, Tex3DS_Texture imported)
{
    if (!imported) {
        
        memset(texture, 0, sizeof(*texture));
        return false;
    }
    const Tex3DS_SubTexture *sub = Tex3DS_GetNumSubTextures(imported) == 1 ?
                                 Tex3DS_GetSubTexture(imported, 0) : NULL;
    bool valid = sub &&
                 texture->tex.fmt == GPU_RGBA8 && texture->tex.width <= 1024 &&
                 texture->tex.height <= 1024 && sub->width && sub->height;
    if (valid)
        texture->sub = *sub;
    Tex3DS_TextureFree(imported);
    if (!valid) {
        C3D_TexDelete(&texture->tex);
        memset(texture, 0, sizeof(*texture));
        return false;
    }
    C3D_TexSetFilter(&texture->tex, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetWrap(&texture->tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    C3D_TexFlush(&texture->tex);
    texture->loaded = true;
    return true;
}

size_t rendererPreparedTextureBytes(const char *path)
{
    if (!path) return 0;
    unsigned low = 0, high = sizeof STORY_PREPARED_TEXTURES / sizeof STORY_PREPARED_TEXTURES[0];
    while (low < high) {
        const unsigned middle = low + (high-low)/2;
        const int order = strcmp(path,STORY_PREPARED_TEXTURES[middle].path);
        if (!order) return STORY_PREPARED_TEXTURES[middle].bytes;
        if (order < 0) high = middle; else low = middle+1;
    }
    return 0;
}

static size_t preparedBytes(const unsigned char *header, size_t bytes)
{
    if (bytes < 21 || header[0] != 1 || header[1] || (header[2] & 0xc0) || header[3] || header[4]) return 0;
    const size_t size = (size_t)(8u << (header[2] & 7)) * (8u << ((header[2] >> 3) & 7)) * 4;
    const uint32_t stored = (uint32_t)header[17] | (uint32_t)header[18] << 8 |
                            (uint32_t)header[19] << 16 | (uint32_t)header[20] << 24;
    return size <= 1024 * 1024 && stored == size << 8 ? size : 0;
}

bool rendererLoadTexture(RenderTexture *texture, const char *path)
{
    if (!texture || !path || texture->loaded)
        return false;
    memset(texture, 0, sizeof(*texture));
    FILE *stream = fopen(path, "rb");
    if (!stream)
        return false;
    const size_t expected = rendererPreparedTextureBytes(path);
    if (expected) {
        unsigned char header[21];
        const bool valid = fread(header,1,sizeof header,stream) == sizeof header &&
            preparedBytes(header,sizeof header) == expected && fseek(stream,0,SEEK_END) == 0 &&
            ftell(stream) == (long)(expected+21) && fseek(stream,0,SEEK_SET) == 0;
        if (!valid) { fclose(stream); return false; }
    }
    Tex3DS_Texture imported = Tex3DS_TextureImportCallback(&texture->tex,NULL,false,textureRead,stream);
    fclose(stream);
    return finishTextureLoad(texture, imported);
}

bool rendererLoadTextureMemory(RenderTexture *texture, const void *data, size_t bytes)
{
    if (!texture || !data || !bytes || texture->loaded)
        return false;
    const size_t expected = preparedBytes(data,bytes);
    if (!expected || bytes != expected + 21) return false;
    memset(texture, 0, sizeof(*texture));
    if (loadService) loadService();
    const bool loaded = finishTextureLoad(texture, Tex3DS_TextureImport(data, bytes, &texture->tex, NULL, false));
    if (loadService) loadService();
    return loaded;
}

bool rendererLoadThumbnail(RenderTexture *texture, const uint16_t *pixels)
{
    if (!texture || !pixels || texture->loaded) return false;
    memset(texture, 0, sizeof(*texture));
    if (!C3D_TexInit(&texture->tex, THUMBNAIL_TEXTURE_WIDTH, THUMBNAIL_TEXTURE_HEIGHT, GPU_RGB565))
        return false;
    if (!thumbnailSwizzle565(pixels, texture->tex.data)) {
        C3D_TexDelete(&texture->tex);
        memset(texture, 0, sizeof(*texture));
        return false;
    }
    texture->sub = (Tex3DS_SubTexture){THUMBNAIL_WIDTH, THUMBNAIL_HEIGHT, 0, 1,
        (float)THUMBNAIL_WIDTH / THUMBNAIL_TEXTURE_WIDTH,
        1.0f - (float)THUMBNAIL_HEIGHT / THUMBNAIL_TEXTURE_HEIGHT};
    C3D_TexSetFilter(&texture->tex, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetWrap(&texture->tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    C3D_TexFlush(&texture->tex);
    texture->loaded = true;
    return true;
}

void rendererFreeTexture(RenderTexture *texture)
{
    if (texture && texture->loaded) {
        C3D_TexDelete(&texture->tex);
        memset(texture, 0, sizeof(*texture));
    }
}

Tex3DS_SubTexture rendererSubRect(const RenderTexture *texture,
                                 float x, float y, float width, float height)
{
    Tex3DS_SubTexture result = {0};
    if (!texture || !texture->loaded || x < 0 || y < 0 || width <= 0 || height <= 0 ||
        x + width > texture->sub.width || y + height > texture->sub.height)
        return result;
    const Tex3DS_SubTexture *source = &texture->sub;
    result.width = (u16)width;
    result.height = (u16)height;
    result.left = source->left + (source->right - source->left) * x / source->width;
    result.right = source->left + (source->right - source->left) * (x + width) / source->width;
    result.top = source->top + (source->bottom - source->top) * y / source->height;
    result.bottom = source->top + (source->bottom - source->top) * (y + height) / source->height;
    return result;
}

void rendererFrameBegin(void)
{
    usedVertices = 0;
    batchStart = 0;
    batchReady = false;
    C3D_BindProgram(&program);
}

void rendererFlush(void)
{
    if (batchReady && usedVertices > batchStart) {
        
        GSPGPU_FlushDataCache(vertices + batchStart,
                             (usedVertices - batchStart) * sizeof(*vertices));
        C3D_DrawArrays(GPU_TRIANGLES, (int)batchStart, (int)(usedVertices - batchStart));
    }
    batchStart = usedVertices;
    batchReady = false;
}

void rendererBeginScreen(C3D_RenderTarget *target, float width, float height)
{
    rendererFlush();
    C3D_FrameDrawOn(target);
    C3D_Mtx projection;
    Mtx_OrthoTilt(&projection, 0.0f, width, height, 0.0f, 0.0f, 1.0f, true);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, projectionLocation, &projection);
}

static void appendQuad(const Tex3DS_SubTexture *rectA, const Tex3DS_SubTexture *rectB,
                       float x, float y, float width, float height)
{
    Vertex corners[4] = {
        {x, y, 0.5f, 0, 0, 0, 0},
        {x + width, y, 0.5f, 0, 0, 0, 0},
        {x, y + height, 0.5f, 0, 0, 0, 0},
        {x + width, y + height, 0.5f, 0, 0, 0, 0}
    };
    Tex3DS_SubTextureTopLeft(rectA, &corners[0].u0, &corners[0].v0);
    Tex3DS_SubTextureTopRight(rectA, &corners[1].u0, &corners[1].v0);
    Tex3DS_SubTextureBottomLeft(rectA, &corners[2].u0, &corners[2].v0);
    Tex3DS_SubTextureBottomRight(rectA, &corners[3].u0, &corners[3].v0);
    Tex3DS_SubTextureTopLeft(rectB, &corners[0].u1, &corners[0].v1);
    Tex3DS_SubTextureTopRight(rectB, &corners[1].u1, &corners[1].v1);
    Tex3DS_SubTextureBottomLeft(rectB, &corners[2].u1, &corners[2].v1);
    Tex3DS_SubTextureBottomRight(rectB, &corners[3].u1, &corners[3].v1);
    static const unsigned order[6] = {0, 2, 1, 1, 2, 3};
    for (unsigned i = 0; i < 6; ++i)
        vertices[usedVertices++] = corners[order[i]];
}

static void imageBatch(const RenderTexture *a, const RenderTexture *b,
                       float mix, float opacity, u32 rgba, bool product)
{
    if (!imageMode || productMode != product) {
        rendererFlush();
        imageEnvironment(product);
    }
    opacity = unit(opacity);
    const unsigned amount = (unsigned)(unit(mix) * 255.0f + 0.5f);
    if (!batchReady || batchA != a || batchB != b || batchColor != rgba ||
        batchMix != amount || batchOpacity != opacity) {
        rendererFlush();
        batchA = a; batchB = b; batchColor = rgba;
        batchMix = amount; batchOpacity = opacity;
        C3D_TexBind(0, (C3D_Tex *)&a->tex);
        C3D_TexBind(1, (C3D_Tex *)&b->tex);
        C3D_TexEnvColor(C3D_GetTexEnv(0), amount * 0x01010101u);
        const float alpha = ((rgba >> 24) & 255u) * (opacity / 255.0f);
        C3D_FixedAttribSet(3, (rgba & 255u) * (alpha / 255.0f),
                          ((rgba >> 8) & 255u) * (alpha / 255.0f),
                          ((rgba >> 16) & 255u) * (alpha / 255.0f), alpha);
        batchReady = true;
    }
}

bool rendererDraw(const RenderTexture *a, const Tex3DS_SubTexture *rectA,
                  const RenderTexture *b, const Tex3DS_SubTexture *rectB,
                  float x, float y, float width, float height,
                  float mix, float opacity, u32 rgba)
{
    if (!vertices || !a || !a->loaded || width <= 0 || height == 0)
        return false;
    if (!b)
        b = a;
    if (!b->loaded)
        return false;
    if (!rectA)
        rectA = &a->sub;
    if (!rectB)
        rectB = b == a ? rectA : &b->sub;
    if (!rectA->width || !rectA->height || !rectB->width || !rectB->height)
        return false;
    if (opacity <= 0.0f)
        return true;
    if (usedVertices + VERTICES_PER_QUAD > MAX_QUADS * VERTICES_PER_QUAD)
        return false;

    imageBatch(a, b, mix, opacity, rgba, false);

    appendQuad(rectA, rectB, x, y, width, height);
    return true;
}

bool rendererDrawRotated(const RenderTexture *a, const Tex3DS_SubTexture *rectA,
                         const RenderTexture *b, const Tex3DS_SubTexture *rectB,
                         float x, float y, float width, float height, float degrees,
                         float mix, float opacity, u32 rgba)
{
    if (!isfinite(degrees)) return false;
    if (!rendererDraw(a,rectA,b,rectB,x,y,width,height,mix,opacity,rgba)) return false;
    if (opacity <= 0 || degrees == 0) return true;
    const float angle=degrees*(3.14159265358979323846f/180.0f);
    const float cosine=cosf(angle), sine=sinf(angle);
    const float centerX=x+width*.5f, centerY=y+height*.5f;
    for (unsigned i=usedVertices-VERTICES_PER_QUAD;i<usedVertices;++i) {
        Vertex *point=&vertices[i];
        const float dx=point->x-centerX, dy=point->y-centerY;
        point->x=centerX+cosine*dx-sine*dy;
        point->y=centerY+sine*dx+cosine*dy;
    }
    return true;
}

bool rendererDrawProduct(const RenderTexture *image, const Tex3DS_SubTexture *imageRect,
                         const RenderTexture *mask, const Tex3DS_SubTexture *maskRect,
                         float x, float y, float width, float height, float opacity)
{
    if (!vertices || !image || !mask || !image->loaded || !mask->loaded ||
        !isfinite(opacity) || width <= 0 || height == 0) return false;
    if (!imageRect) imageRect = &image->sub;
    if (!maskRect) maskRect = &mask->sub;
    if (!imageRect->width || !imageRect->height || !maskRect->width || !maskRect->height) return false;
    if (opacity <= 0) return true;
    if (usedVertices + VERTICES_PER_QUAD > MAX_QUADS * VERTICES_PER_QUAD) return false;
    imageBatch(image, mask, 0, opacity, 0xffffffffu, true);
    appendQuad(imageRect, maskRect, x, y, width, height);
    return true;
}

bool rendererDrawRadial(const RenderTexture *texture, float x, float y,
                        float width, float height, float progress)
{
    float points[6][2];
    if (!vertices || !texture || !texture->loaded || width <= 0 || height <= 0 ||
        !isfinite(progress)) return false;
    const size_t count = radialFillBoundary(progress, points);
    if (!count) return true;
    if (usedVertices + (count - 1) * 3 > MAX_QUADS * VERTICES_PER_QUAD) return false;
    imageBatch(texture, texture, 0, 1, 0xffffffffu, false);
    float leftU, leftV, rightU, rightV, bottomU, bottomV;
    Tex3DS_SubTextureTopLeft(&texture->sub, &leftU, &leftV);
    Tex3DS_SubTextureTopRight(&texture->sub, &rightU, &rightV);
    Tex3DS_SubTextureBottomLeft(&texture->sub, &bottomU, &bottomV);
    for (size_t i = 1; i < count; ++i) {
        const float triangle[3][2] = {{.5f,.5f},{points[i-1][0],points[i-1][1]},
                                      {points[i][0],points[i][1]}};
        for (unsigned j = 0; j < 3; ++j) {
            const float u = triangle[j][0], v = triangle[j][1];
            const float texU = leftU + (rightU-leftU)*u + (bottomU-leftU)*v;
            const float texV = leftV + (rightV-leftV)*u + (bottomV-leftV)*v;
            vertices[usedVertices++] = (Vertex){x+width*u,y+height*v,.5f,texU,texV,texU,texV};
        }
    }
    return true;
}

bool rendererDrawDissolve(const RenderTexture *image, const Tex3DS_SubTexture *imageRect,
                          const RenderTexture *mask, const Tex3DS_SubTexture *maskRect,
                          float x, float y, float width, float height, float progress,
                          unsigned ramp, bool reverse, float opacity, u32 rgba)
{
    if (!vertices || !mask || !mask->loaded || (image && !image->loaded) ||
        width <= 0 || height == 0 || !isfinite(progress) || !isfinite(opacity) ||
        ramp < 8 || ramp > 256 || (ramp & (ramp-1)) ||
        usedVertices + VERTICES_PER_QUAD > MAX_QUADS * VERTICES_PER_QUAD) return false;
    if (!maskRect) maskRect = &mask->sub;
    if (!imageRect) imageRect = image ? &image->sub : maskRect;
    if (!maskRect->width || !maskRect->height || !imageRect->width || !imageRect->height) return false;
    if (progress <= 0 || opacity <= 0) return true;
    rendererFlush();
    for (int i = 0; i < 6; ++i) C3D_TexEnvInit(C3D_GetTexEnv(i));
    const MaskParameters parameters = maskParametersRamp(progress,ramp);
    C3D_TexEnv *env = C3D_GetTexEnv(0);
    C3D_TexEnvSrc(env,C3D_Alpha,GPU_TEXTURE1,GPU_CONSTANT,GPU_CONSTANT);
    C3D_TexEnvOpAlpha(env,reverse ? GPU_TEVOP_A_ONE_MINUS_SRC_R : GPU_TEVOP_A_SRC_R,
                     GPU_TEVOP_A_SRC_ALPHA,GPU_TEVOP_A_SRC_ALPHA);
    C3D_TexEnvFunc(env,C3D_Alpha,parameters.additive ? GPU_ADD : GPU_SUBTRACT);
    C3D_TexEnvColor(env,(u32)parameters.offset << 24);
    unsigned next = 1;
    for (unsigned factor = 256/ramp, stage = 0; factor > 1; ++stage) {
        const bool four = factor >= 4;
        C3D_TexEnvScale(C3D_GetTexEnv((int)stage),C3D_Alpha,four ? GPU_TEVSCALE_4 : GPU_TEVSCALE_2);
        factor /= four ? 4u : 2u;
        next = stage+1;
    }
    // El color ya viene multiplicado por su alfa... el control de Ren'Py va una sola vez, que no se oscurezca de más.
    env = C3D_GetTexEnv((int)next++);
    C3D_TexEnvSrc(env,C3D_RGB,image ? GPU_TEXTURE0 : GPU_CONSTANT,GPU_PREVIOUS,GPU_CONSTANT);
    C3D_TexEnvOpRgb(env,GPU_TEVOP_RGB_SRC_COLOR,GPU_TEVOP_RGB_SRC_ALPHA,GPU_TEVOP_RGB_SRC_COLOR);
    C3D_TexEnvFunc(env,C3D_RGB,GPU_MODULATE);
    C3D_TexEnvSrc(env,C3D_Alpha,GPU_PREVIOUS,image ? GPU_TEXTURE0 : GPU_CONSTANT,GPU_CONSTANT);
    C3D_TexEnvFunc(env,C3D_Alpha,GPU_MODULATE);
    C3D_TexEnvColor(env,0xffffffffu);
    env = C3D_GetTexEnv((int)next);
    C3D_TexEnvSrc(env,C3D_Both,GPU_PREVIOUS,GPU_PRIMARY_COLOR,GPU_PRIMARY_COLOR);
    C3D_TexEnvFunc(env,C3D_Both,GPU_MODULATE);
    C3D_TexBind(0,(C3D_Tex *)&(image ? image : mask)->tex);
    C3D_TexBind(1,(C3D_Tex *)&mask->tex);
    const float alpha = ((rgba >> 24)&255u)*(unit(opacity)/255.0f);
    C3D_FixedAttribSet(3,(rgba&255u)*(alpha/255.0f),((rgba>>8)&255u)*(alpha/255.0f),
                      ((rgba>>16)&255u)*(alpha/255.0f),alpha);
    imageMode = false;
    const unsigned start = usedVertices;
    appendQuad(imageRect,maskRect,x,y,width,height);
    GSPGPU_FlushDataCache(vertices+start,VERTICES_PER_QUAD*sizeof(*vertices));
    C3D_DrawArrays(GPU_TRIANGLES,(int)start,VERTICES_PER_QUAD);
    batchStart = usedVertices;
    return true;
}

bool rendererDrawMaskRamp(const RenderTexture *mask, float x, float y,
                          float width, float height, float progress, unsigned ramp, bool reverse)
{
    const Tex3DS_SubTexture rect = rendererSubRect(mask,0,0,width,height);
    return rendererDrawDissolve(NULL,NULL,mask,&rect,x,y,width,height,progress,ramp,reverse,1,0xff000000u);
}

bool rendererDrawMask(const RenderTexture *mask, float x, float y,
                      float width, float height, float progress)
{
    return rendererDrawMaskRamp(mask,x,y,width,height,progress,32,false);
}
