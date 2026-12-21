# SAM 2.1 (Hiera-T, and the larger sizes: SIZES), written out for export: the same network as Meta's
# SAM 2 (github.com/facebookresearch/sam2; Copyright (c) Meta Platforms, Inc.
# and affiliates; Apache License 2.0, ../SubjectModel/LICENSE), its parameter
# names matching the released checkpoint, so the trained weights load into it
# as data. Changed from SAM 2's code for Timing Lab: one module per model to
# export, rotary attention with cosines and sines, memories and pointers in
# separately, any working size (set_image_size).
import math
import os

import torch
import torch.nn as nn
import torch.nn.functional as F

C = 256   # hidden_dim
MEM = 64  # mem_dim
FEAT = 64  # The top-level features' side: the image's / 16 (SAM 2 is trained at 1024).


def set_image_size(side):
    global FEAT
    FEAT = side // 16


# The image encoder of each released size (SAM 2.1's configs: sam2.1_hiera_*.yaml);
# the rest of the network is the same in all of them.
SIZES = {
    "tiny": dict(trunk=dict(embed_dim=96, heads=1, stages=(1, 2, 7, 2), global_att_blocks=(5, 7, 9), bkg=(7, 7),
                            window_spec=(8, 4, 14, 7)), neck=(768, 384, 192, 96)),
    "small": dict(trunk=dict(embed_dim=96, heads=1, stages=(1, 2, 11, 2), global_att_blocks=(7, 10, 13), bkg=(7, 7),
                             window_spec=(8, 4, 14, 7)), neck=(768, 384, 192, 96)),
    "base_plus": dict(trunk=dict(embed_dim=112, heads=2, stages=(2, 3, 16, 3), global_att_blocks=(12, 16, 20), bkg=(14, 14),
                                 window_spec=(8, 4, 14, 7)), neck=(896, 448, 224, 112)),
    "large": dict(trunk=dict(embed_dim=144, heads=2, stages=(2, 6, 36, 4), global_att_blocks=(23, 33, 43), bkg=(7, 7),
                             window_spec=(8, 4, 16, 8)), neck=(1152, 576, 288, 144)),
}
SIZE_NAME = "tiny"


def size_of_checkpoint(path):
    name = os.path.basename(path)
    for key in ("base_plus", "small", "large", "tiny"):
        if key in name:
            return key
    raise ValueError("which size is " + name + "? (sam2.1_hiera_{tiny,small,base_plus,large}.pt)")


class MLP(nn.Module):
    def __init__(self, i, h, o, n, act=nn.ReLU, sigmoid=False):
        super().__init__()
        hs = [h] * (n - 1)
        self.layers = nn.ModuleList(nn.Linear(a, b) for a, b in zip([i] + hs, hs + [o]))
        self.act = act()
        self.sigmoid = sigmoid
        self.n = n

    def forward(self, x):
        for k, layer in enumerate(self.layers):
            x = self.act(layer(x)) if k < self.n - 1 else layer(x)
        return torch.sigmoid(x) if self.sigmoid else x


class LayerNorm2d(nn.Module):
    def __init__(self, c, eps=1e-6):
        super().__init__()
        self.weight = nn.Parameter(torch.ones(c))
        self.bias = nn.Parameter(torch.zeros(c))
        self.eps = eps

    def forward(self, x):
        u = x.mean(1, keepdim=True)
        s = (x - u).pow(2).mean(1, keepdim=True)
        x = (x - u) / torch.sqrt(s + self.eps)
        return self.weight[:, None, None] * x + self.bias[:, None, None]


def sdpa(q, k, v, bias=None):
    # bias: added to the logits (a large negative number masks a key out), or None.
    scale = 1.0 / math.sqrt(q.shape[-1])
    logits = torch.matmul(q, k.transpose(-2, -1)) * scale
    if bias is not None:
        logits = logits + bias
    return torch.matmul(torch.softmax(logits, dim=-1), v)


# --- Image encoder: Hiera trunk + FPN neck --------------------------------------------------------------

def window_partition(x, ws):
    B, H, W, Ch = x.shape
    ph = (ws - H % ws) % ws
    pw = (ws - W % ws) % ws
    if ph or pw:
        x = F.pad(x, (0, 0, 0, pw, 0, ph))
    Hp, Wp = H + ph, W + pw
    x = x.view(B, Hp // ws, ws, Wp // ws, ws, Ch)
    return x.permute(0, 1, 3, 2, 4, 5).reshape(-1, ws, ws, Ch), (Hp, Wp)


def window_unpartition(win, ws, pad_hw, hw):
    Hp, Wp = pad_hw
    H, W = hw
    B = win.shape[0] // (Hp * Wp // ws // ws)
    x = win.reshape(B, Hp // ws, Wp // ws, ws, ws, -1)
    x = x.permute(0, 1, 3, 2, 4, 5).reshape(B, Hp, Wp, -1)
    if Hp > H or Wp > W:
        x = x[:, :H, :W, :]
    return x


class PatchEmbed(nn.Module):
    def __init__(self, dim):
        super().__init__()
        self.proj = nn.Conv2d(3, dim, kernel_size=7, stride=4, padding=3)

    def forward(self, x):
        return self.proj(x).permute(0, 2, 3, 1)


class MultiScaleAttention(nn.Module):
    def __init__(self, dim, dim_out, heads, q_pool):
        super().__init__()
        self.heads = heads
        self.q_pool = q_pool
        self.qkv = nn.Linear(dim, dim_out * 3)
        self.proj = nn.Linear(dim_out, dim_out)

    def forward(self, x):
        B, H, W, _ = x.shape
        qkv = self.qkv(x).reshape(B, H * W, 3, self.heads, -1)
        q, k, v = torch.unbind(qkv, 2)
        if self.q_pool is not None:
            q = q.reshape(B, H, W, -1).permute(0, 3, 1, 2)
            q = self.q_pool(q).permute(0, 2, 3, 1)
            H, W = q.shape[1:3]
            q = q.reshape(B, H * W, self.heads, -1)
        x = sdpa(q.transpose(1, 2), k.transpose(1, 2), v.transpose(1, 2))
        x = x.transpose(1, 2).reshape(B, H, W, -1)
        return self.proj(x)


class MultiScaleBlock(nn.Module):
    def __init__(self, dim, dim_out, heads, q_stride, window):
        super().__init__()
        self.dim, self.dim_out = dim, dim_out
        self.norm1 = nn.LayerNorm(dim, eps=1e-6)
        self.window = window
        self.q_stride = q_stride
        self.pool = nn.MaxPool2d(kernel_size=q_stride, stride=q_stride) if q_stride else None
        self.attn = MultiScaleAttention(dim, dim_out, heads, self.pool)
        self.norm2 = nn.LayerNorm(dim_out, eps=1e-6)
        self.mlp = MLP(dim_out, int(dim_out * 4.0), dim_out, 2, act=nn.GELU)
        if dim != dim_out:
            self.proj = nn.Linear(dim, dim_out)

    def forward(self, x):
        shortcut = x
        x = self.norm1(x)
        if self.dim != self.dim_out:
            shortcut = self.proj(x)
            if self.pool is not None:
                shortcut = self.pool(shortcut.permute(0, 3, 1, 2)).permute(0, 2, 3, 1)
        ws = self.window
        H, W = x.shape[1], x.shape[2]
        if ws > 0:
            x, pad_hw = window_partition(x, ws)
        x = self.attn(x)
        if self.q_stride:
            ws = self.window // self.q_stride[0]
            H, W = shortcut.shape[1:3]
            ph = (ws - H % ws) % ws if ws > 0 else 0
            pw = (ws - W % ws) % ws if ws > 0 else 0
            pad_hw = (H + ph, W + pw)
        if self.window > 0:
            x = window_unpartition(x, ws, pad_hw, (H, W))
        x = shortcut + x
        return x + self.mlp(self.norm2(x))


class Hiera(nn.Module):
    def __init__(self, embed_dim=96, heads=1, stages=(1, 2, 7, 2), global_att_blocks=(5, 7, 9),
                 bkg=(7, 7), window_spec=(8, 4, 14, 7)):
        super().__init__()
        depth = sum(stages)
        self.stage_ends = [sum(stages[:i]) - 1 for i in range(1, len(stages) + 1)]
        q_pool_blocks = [x + 1 for x in self.stage_ends[:-1]][:3]
        self.patch_embed = PatchEmbed(embed_dim)
        self.pos_embed = nn.Parameter(torch.zeros(1, embed_dim, *bkg))
        self.pos_embed_window = nn.Parameter(torch.zeros(1, embed_dim, window_spec[0], window_spec[0]))
        self.blocks = nn.ModuleList()
        cur = 1
        for i in range(depth):
            dim_out = embed_dim
            window = window_spec[cur - 1]
            if i in global_att_blocks:
                window = 0
            if i - 1 in self.stage_ends:
                dim_out = int(embed_dim * 2.0)
                heads = int(heads * 2.0)
                cur += 1
            self.blocks.append(MultiScaleBlock(embed_dim, dim_out, heads, (2, 2) if i in q_pool_blocks else None, window))
            embed_dim = dim_out

    def forward(self, x):
        x = self.patch_embed(x)
        h, w = x.shape[1:3]
        pos = F.interpolate(self.pos_embed, size=(h, w), mode="bicubic")
        win = self.pos_embed_window
        pos = pos + win.tile([a // b for a, b in zip(pos.shape, win.shape)])
        x = x + pos.permute(0, 2, 3, 1)
        outs = []
        for i, blk in enumerate(self.blocks):
            x = blk(x)
            if i in self.stage_ends:
                outs.append(x.permute(0, 3, 1, 2))
        return outs


class NeckConv(nn.Module):
    def __init__(self, i):
        super().__init__()
        self.conv = nn.Conv2d(i, C, kernel_size=1)

    def forward(self, x):
        return self.conv(x)


class FpnNeck(nn.Module):
    def __init__(self, channels=(768, 384, 192, 96), top_down=(2, 3)):
        super().__init__()
        self.convs = nn.ModuleList(NeckConv(c) for c in channels)
        self.top_down = top_down

    def forward(self, xs):
        n = len(self.convs) - 1
        out = [None] * (n + 1)
        prev = None
        for i in range(n, -1, -1):
            lateral = self.convs[n - i](xs[i])
            if i in self.top_down and prev is not None:
                prev = lateral + F.interpolate(prev, scale_factor=2.0, mode="nearest")
            else:
                prev = lateral
            out[i] = prev
        return out


class ImageEncoder(nn.Module):
    def __init__(self):
        super().__init__()
        self.trunk = Hiera(**SIZES[SIZE_NAME]["trunk"])
        self.neck = FpnNeck(SIZES[SIZE_NAME]["neck"])

    def forward(self, x):
        return self.neck(self.trunk(x))[:-1]  # scalp 1: stride 4, 8, 16


def sine_pe_2d(num_pos_feats, h, w, temperature=10000.0):
    # PositionEmbeddingSine (normalize, scale 2 pi) for an h x w map: [1, num_pos_feats, h, w].
    npf = num_pos_feats // 2
    scale = 2 * math.pi
    y = torch.arange(1, h + 1, dtype=torch.float32).view(1, -1, 1).repeat(1, 1, w)
    x = torch.arange(1, w + 1, dtype=torch.float32).view(1, 1, -1).repeat(1, h, 1)
    y = y / (y[:, -1:, :] + 1e-6) * scale
    x = x / (x[:, :, -1:] + 1e-6) * scale
    dim_t = torch.arange(npf, dtype=torch.float32)
    dim_t = temperature ** (2 * torch.div(dim_t, 2, rounding_mode="floor") / npf)
    px = x[:, :, :, None] / dim_t
    py = y[:, :, :, None] / dim_t
    px = torch.stack((px[:, :, :, 0::2].sin(), px[:, :, :, 1::2].cos()), dim=4).flatten(3)
    py = torch.stack((py[:, :, :, 0::2].sin(), py[:, :, :, 1::2].cos()), dim=4).flatten(3)
    return torch.cat((py, px), dim=3).permute(0, 3, 1, 2)


def sine_pe_1d(pos, dim, temperature=10000.0):
    pe_dim = dim // 2
    dim_t = torch.arange(pe_dim, dtype=torch.float32)
    dim_t = temperature ** (2 * torch.div(dim_t, 2, rounding_mode="floor") / pe_dim)
    p = pos.unsqueeze(-1) / dim_t
    return torch.cat([p.sin(), p.cos()], dim=-1)


# --- Memory attention ---------------------------------------------------------------------------------------

class Attention(nn.Module):
    def __init__(self, dim, heads, downsample=1, kv_in=None):
        super().__init__()
        kv_in = kv_in or dim
        self.internal = dim // downsample
        self.heads = heads
        self.q_proj = nn.Linear(dim, self.internal)
        self.k_proj = nn.Linear(kv_in, self.internal)
        self.v_proj = nn.Linear(kv_in, self.internal)
        self.out_proj = nn.Linear(self.internal, dim)

    def split(self, x):
        b, n, c = x.shape
        return x.reshape(b, n, self.heads, c // self.heads).transpose(1, 2)

    def forward(self, q, k, v):
        q, k, v = self.split(self.q_proj(q)), self.split(self.k_proj(k)), self.split(self.v_proj(v))
        out = sdpa(q, k, v)
        b, h, n, c = out.shape
        return self.out_proj(out.transpose(1, 2).reshape(b, n, h * c))


def rope_tables(dim, theta=10000.0):
    freqs = 1.0 / (theta ** (torch.arange(0, dim, 4)[: (dim // 4)].float() / dim))
    t = torch.arange(FEAT * FEAT, dtype=torch.float32)
    tx = t % FEAT
    ty = torch.div(t, FEAT, rounding_mode="floor")
    angles = torch.cat([torch.outer(tx, freqs), torch.outer(ty, freqs)], dim=-1)
    return torch.cos(angles), torch.sin(angles)


def rotate(x, cos, sin):
    shape = x.shape
    pairs = x.reshape(*shape[:-1], shape[-1] // 2, 2)
    re, im = pairs[..., 0], pairs[..., 1]
    return torch.stack([re * cos - im * sin, re * sin + im * cos], dim=-1).reshape(shape)


class RoPEAttention(Attention):
    def __init__(self, kv_in=None):
        super().__init__(C, 1, 1, kv_in)

    def forward(self, cos, sin, q, k_spatial, v_spatial, k_ptr=None, v_ptr=None, bias=None):
        # One head. Keys: spatial memory (frames of 4096 tokens, turned), then pointers (not turned).
        # cos, sin: rope_tables(C), shared by every layer.
        q = rotate(self.q_proj(q), cos, sin)
        ks = self.k_proj(k_spatial)
        vs = self.v_proj(v_spatial)
        ks = rotate(ks.reshape(1, -1, FEAT * FEAT, ks.shape[-1]), cos, sin).reshape(1, -1, ks.shape[-1])
        if k_ptr is not None:
            ks = torch.cat([ks, self.k_proj(k_ptr)], dim=1)
            vs = torch.cat([vs, self.v_proj(v_ptr)], dim=1)
        return self.out_proj(sdpa(q, ks, vs, bias))


class MemoryAttentionLayer(nn.Module):
    def __init__(self):
        super().__init__()
        self.self_attn = RoPEAttention()
        self.cross_attn_image = RoPEAttention(kv_in=MEM)
        self.linear1 = nn.Linear(C, 2048)
        self.linear2 = nn.Linear(2048, C)
        self.norm1 = nn.LayerNorm(C)
        self.norm2 = nn.LayerNorm(C)
        self.norm3 = nn.LayerNorm(C)

    def forward(self, cos, sin, x, mem, mem_pos, ptrs, ptr_pos, bias=None):
        t = self.norm1(x)
        x = x + self.self_attn(cos, sin, t, t, t)
        t = self.norm2(x)
        x = x + self.cross_attn_image(cos, sin, t, mem + mem_pos, mem, ptrs + ptr_pos, ptrs, bias)
        t = self.norm3(x)
        return x + self.linear2(F.relu(self.linear1(t)))


class MemoryAttention(nn.Module):
    def __init__(self):
        super().__init__()
        self.layers = nn.ModuleList(MemoryAttentionLayer() for _ in range(4))
        self.norm = nn.LayerNorm(C)


# --- Memory encoder ------------------------------------------------------------------------------------------

class MaskDownSampler(nn.Module):
    def __init__(self):
        super().__init__()
        layers = []
        cin = 1
        for _ in range(4):
            cout = cin * 4
            layers += [nn.Conv2d(cin, cout, kernel_size=3, stride=2, padding=1), LayerNorm2d(cout), nn.GELU()]
            cin = cout
        layers.append(nn.Conv2d(cin, C, kernel_size=1))
        self.encoder = nn.Sequential(*layers)

    def forward(self, x):
        return self.encoder(x)


class CXBlock(nn.Module):
    def __init__(self, dim=C):
        super().__init__()
        self.dwconv = nn.Conv2d(dim, dim, kernel_size=7, padding=3, groups=dim)
        self.norm = LayerNorm2d(dim)
        self.pwconv1 = nn.Linear(dim, 4 * dim)
        self.pwconv2 = nn.Linear(4 * dim, dim)
        self.gamma = nn.Parameter(torch.ones(dim))

    def forward(self, x):
        y = self.norm(self.dwconv(x)).permute(0, 2, 3, 1)
        y = self.gamma * self.pwconv2(F.gelu(self.pwconv1(y)))
        return x + y.permute(0, 3, 1, 2)


class Fuser(nn.Module):
    def __init__(self):
        super().__init__()
        self.layers = nn.ModuleList(CXBlock() for _ in range(2))

    def forward(self, x):
        for layer in self.layers:
            x = layer(x)
        return x


class MemoryEncoder(nn.Module):
    def __init__(self):
        super().__init__()
        self.mask_downsampler = MaskDownSampler()
        self.pix_feat_proj = nn.Conv2d(C, C, kernel_size=1)
        self.fuser = Fuser()
        self.out_proj = nn.Conv2d(C, MEM, kernel_size=1)

    def forward(self, pix, mask):
        return self.out_proj(self.fuser(self.pix_feat_proj(pix) + self.mask_downsampler(mask)))


# --- Prompt encoder and mask decoder ---------------------------------------------------------------------

class PositionEmbeddingRandom(nn.Module):
    def __init__(self, n=C // 2):
        super().__init__()
        self.register_buffer("positional_encoding_gaussian_matrix", torch.randn((2, n)))

    def encode(self, coords):  # coords in 0..1
        coords = (2 * coords - 1) @ self.positional_encoding_gaussian_matrix
        coords = 2 * math.pi * coords
        return torch.cat([torch.sin(coords), torch.cos(coords)], dim=-1)

    def grid(self, h, w):
        g = torch.ones((h, w), dtype=torch.float32)
        y = (g.cumsum(dim=0) - 0.5) / h
        x = (g.cumsum(dim=1) - 0.5) / w
        return self.encode(torch.stack([x, y], dim=-1)).permute(2, 0, 1)


class PromptEncoder(nn.Module):
    def __init__(self):
        super().__init__()
        self.pe_layer = PositionEmbeddingRandom()
        self.point_embeddings = nn.ModuleList(nn.Embedding(1, C) for _ in range(4))
        self.not_a_point_embed = nn.Embedding(1, C)
        self.mask_downscaling = nn.Sequential(
            nn.Conv2d(1, 4, kernel_size=2, stride=2), LayerNorm2d(4), nn.GELU(),
            nn.Conv2d(4, 16, kernel_size=2, stride=2), LayerNorm2d(16), nn.GELU(),
            nn.Conv2d(16, C, kernel_size=1))
        self.no_mask_embed = nn.Embedding(1, C)


class TwoWayBlock(nn.Module):
    def __init__(self, skip_first_pe):
        super().__init__()
        self.self_attn = Attention(C, 8)
        self.norm1 = nn.LayerNorm(C)
        self.cross_attn_token_to_image = Attention(C, 8, 2)
        self.norm2 = nn.LayerNorm(C)
        self.mlp = MLP(C, 2048, C, 2)
        self.norm3 = nn.LayerNorm(C)
        self.norm4 = nn.LayerNorm(C)
        self.cross_attn_image_to_token = Attention(C, 8, 2)
        self.skip_first_pe = skip_first_pe

    def forward(self, queries, keys, qpe, kpe):
        if self.skip_first_pe:
            queries = self.self_attn(queries, queries, queries)
        else:
            q = queries + qpe
            queries = queries + self.self_attn(q, q, queries)
        queries = self.norm1(queries)
        queries = self.norm2(queries + self.cross_attn_token_to_image(queries + qpe, keys + kpe, keys))
        queries = self.norm3(queries + self.mlp(queries))
        keys = self.norm4(keys + self.cross_attn_image_to_token(keys + kpe, queries + qpe, queries))
        return queries, keys


class TwoWayTransformer(nn.Module):
    def __init__(self):
        super().__init__()
        self.layers = nn.ModuleList(TwoWayBlock(i == 0) for i in range(2))
        self.final_attn_token_to_image = Attention(C, 8, 2)
        self.norm_final_attn = nn.LayerNorm(C)

    def forward(self, image, image_pe, points):
        keys = image.flatten(2).permute(0, 2, 1)
        kpe = image_pe.flatten(2).permute(0, 2, 1)
        queries = points
        for layer in self.layers:
            queries, keys = layer(queries, keys, points, kpe)
        queries = queries + self.final_attn_token_to_image(queries + points, keys + kpe, keys)
        return self.norm_final_attn(queries), keys


class MaskDecoder(nn.Module):
    def __init__(self):
        super().__init__()
        self.transformer = TwoWayTransformer()
        self.iou_token = nn.Embedding(1, C)
        self.mask_tokens = nn.Embedding(4, C)
        self.obj_score_token = nn.Embedding(1, C)
        self.output_upscaling = nn.Sequential(
            nn.ConvTranspose2d(C, C // 4, kernel_size=2, stride=2), LayerNorm2d(C // 4), nn.GELU(),
            nn.ConvTranspose2d(C // 4, C // 8, kernel_size=2, stride=2), nn.GELU())
        self.conv_s0 = nn.Conv2d(C, C // 8, kernel_size=1)
        self.conv_s1 = nn.Conv2d(C, C // 4, kernel_size=1)
        self.output_hypernetworks_mlps = nn.ModuleList(MLP(C, C, C // 8, 3) for _ in range(4))
        self.iou_prediction_head = MLP(C, 256, 4, 3, sigmoid=True)
        self.pred_obj_score_head = MLP(C, C, 1, 3)

    def forward(self, image, image_pe, sparse, dense, high0, high1):
        tokens = torch.cat([self.obj_score_token.weight, self.iou_token.weight, self.mask_tokens.weight], dim=0)
        tokens = torch.cat((tokens.unsqueeze(0), sparse), dim=1)
        src = image + dense
        hs, src = self.transformer(src, image_pe, tokens)
        iou_out = hs[:, 1, :]
        mask_out = hs[:, 2:6, :]
        src = src.transpose(1, 2).reshape(1, C, FEAT, FEAT)
        dc1, ln1, act1, dc2, act2 = self.output_upscaling
        up = act1(ln1(dc1(src) + high1))
        up = act2(dc2(up) + high0)
        hyper = torch.stack([self.output_hypernetworks_mlps[i](mask_out[:, i, :]) for i in range(4)], dim=1)
        b, c, h, w = up.shape
        masks = (hyper @ up.view(b, c, h * w)).view(b, -1, h, w)
        return masks, self.iou_prediction_head(iou_out), mask_out, self.pred_obj_score_head(hs[:, 0, :])


class SAM2Tiny(nn.Module):
    def __init__(self):
        super().__init__()
        self.image_encoder = ImageEncoder()
        self.memory_attention = MemoryAttention()
        self.memory_encoder = MemoryEncoder()
        self.sam_prompt_encoder = PromptEncoder()
        self.sam_mask_decoder = MaskDecoder()
        self.maskmem_tpos_enc = nn.Parameter(torch.zeros(7, 1, 1, MEM))
        self.no_mem_embed = nn.Parameter(torch.zeros(1, 1, C))
        self.no_mem_pos_enc = nn.Parameter(torch.zeros(1, 1, C))
        self.no_obj_ptr = nn.Parameter(torch.zeros(1, C))
        self.no_obj_embed_spatial = nn.Parameter(torch.zeros(1, MEM))
        self.obj_ptr_proj = MLP(C, C, C, 3)
        self.obj_ptr_tpos_proj = nn.Linear(C, MEM)


def load(checkpoint):
    global SIZE_NAME
    SIZE_NAME = size_of_checkpoint(checkpoint)
    model = SAM2Tiny()
    state = torch.load(checkpoint, map_location="cpu", weights_only=True)["model"]
    missing, unexpected = model.load_state_dict(state, strict=False)
    return model, missing, unexpected
