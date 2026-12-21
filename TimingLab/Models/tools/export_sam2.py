# Exports SAM 2.1 (sam2_tiny.py, any released size, the checkpoint's weights loaded as data) as
# four ONNX models for Timing Lab's masking:
#   encoder           image -> features (+ the decoder's high-resolution features)
#   decoder           features + points + mask -> 4 masks, IoUs, object pointers, object score
#   memory_attention  current features + memories + object pointers -> conditioned features
#   memory_encoder    features + mask logits -> a memory
# Usage: python -I export_sam2.py <checkpoint> <out dir>
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import torch
import torch.nn as nn
import torch.nn.functional as F

import sam2_tiny as S

checkpoint, out_dir = sys.argv[1], sys.argv[2]
SIZE = int(os.environ.get("SAM_SIZE", "1024"))
S.set_image_size(SIZE)
model, missing, unexpected = S.load(checkpoint)
print("missing:", missing)
print("unexpected:", unexpected)
model.eval()
C, MEM, FEAT = S.C, S.MEM, S.FEAT
LOW = FEAT * 4  # The decoder's masks' side.


class Encoder(nn.Module):
    def __init__(self):
        super().__init__()
        self.m = model
        self.register_buffer("mean", torch.tensor([0.485, 0.456, 0.406]).view(1, 3, 1, 1))
        self.register_buffer("std", torch.tensor([0.229, 0.224, 0.225]).view(1, 3, 1, 1))

    def forward(self, image):  # [1, 3, SIZE, SIZE], RGB 0..1
        f0, f1, f2 = self.m.image_encoder((image - self.mean) / self.std)
        dec = self.m.sam_mask_decoder
        return f2, dec.conv_s0(f0), dec.conv_s1(f1)  # [1,256,64,64], [1,32,256,256], [1,64,128,128]


class Decoder(nn.Module):
    def __init__(self):
        super().__init__()
        self.m = model
        self.register_buffer("dense_pe", model.sam_prompt_encoder.pe_layer.grid(FEAT, FEAT).unsqueeze(0))

    def forward(self, features, high0, high1, points, labels, mask_input, has_mask, with_memory):
        # features: [1,256,64,64], memory-conditioned (with_memory 1) or raw (0: no_mem_embed added).
        # points: [1,N,2] in 1024 pixels; labels: [1,N] (1 subject, 0 not, -1 padding).
        # mask_input: [1,1,256,256] logits, used where has_mask is 1.
        m = self.m
        pe = m.sam_prompt_encoder
        features = features + (1.0 - with_memory.reshape(1, 1, 1, 1)) * m.no_mem_embed.reshape(1, C, 1, 1)
        pts = points + 0.5
        pts = torch.cat([pts, torch.zeros_like(pts[:, :1, :])], dim=1)
        lab = torch.cat([labels, -torch.ones_like(labels[:, :1])], dim=1).unsqueeze(-1)
        emb = pe.pe_layer.encode(pts / float(SIZE))
        emb = emb * (lab != -1).float() + pe.not_a_point_embed.weight * (lab == -1).float()
        emb = emb + pe.point_embeddings[0].weight * (lab == 0).float() + pe.point_embeddings[1].weight * (lab == 1).float()
        hm = has_mask.reshape(1, 1, 1, 1)
        dense = hm * pe.mask_downscaling(mask_input) + (1.0 - hm) * pe.no_mask_embed.weight.reshape(1, C, 1, 1)
        masks, iou, tokens, score = m.sam_mask_decoder(features, self.dense_pe, emb, dense, high0, high1)
        ptrs = m.obj_ptr_proj(tokens)  # [1,4,256]
        appearing = (score > 0).float().reshape(1, 1, 1)
        ptrs = appearing * ptrs + (1.0 - appearing) * m.no_obj_ptr.reshape(1, 1, C)
        return masks, iou, ptrs, score


class MemoryEncoder(nn.Module):
    def __init__(self):
        super().__init__()
        self.m = model

    def forward(self, features, mask, binarize, score):
        # features: raw [1,256,64,64]; mask: [1,1,256,256] logits; binarize: [1] (1: a prompted frame).
        high = F.interpolate(mask, size=(SIZE, SIZE), mode="bilinear", align_corners=False)
        b = binarize.reshape(1, 1, 1, 1)
        for_mem = b * (high > 0).float() + (1.0 - b) * torch.sigmoid(high)
        for_mem = for_mem * 20.0 - 10.0
        feats = self.m.memory_encoder(features, for_mem)
        appearing = (score > 0).float().reshape(1, 1, 1, 1)
        return feats + (1.0 - appearing) * self.m.no_obj_embed_spatial.reshape(1, MEM, 1, 1)


class MemoryAttention(nn.Module):
    def __init__(self):
        super().__init__()
        self.m = model
        self.register_buffer("vision_pos", S.sine_pe_2d(C, FEAT, FEAT).flatten(2).permute(0, 2, 1))   # [1,4096,256]
        self.register_buffer("memory_pos", S.sine_pe_2d(MEM, FEAT, FEAT).flatten(2).permute(0, 2, 1))  # [1,4096,64]
        cos, sin = S.rope_tables(C)
        self.register_buffer("cos", cos)
        self.register_buffer("sin", sin)

    def forward(self, features, memory, memory_slot, pointers, pointer_offsets):
        # features: raw [1,256,64,64]; memory: [M,64,64,64]; memory_slot: [M] int64 (the
        # maskmem_tpos_enc row: num_maskmem - t_pos - 1); pointers: [P,256];
        # pointer_offsets: [P] (signed frame distance / t_diff_max).
        m = self.m
        curr = features.flatten(2).permute(0, 2, 1)
        mem = memory.flatten(2).permute(0, 2, 1)  # [M,4096,64]
        tpos = m.maskmem_tpos_enc.reshape(-1, MEM)[memory_slot]
        mem_pos = (self.memory_pos + tpos.unsqueeze(1)).reshape(1, -1, MEM)
        mem = mem.reshape(1, -1, MEM)
        ptr_pos = m.obj_ptr_tpos_proj(S.sine_pe_1d(pointer_offsets, C))  # [P,64]
        ptrs = pointers.reshape(-1, C // MEM, MEM).reshape(1, -1, MEM)
        ptr_pos = ptr_pos.repeat_interleave(C // MEM, dim=0).unsqueeze(0)
        x = curr + 0.1 * self.vision_pos
        for layer in m.memory_attention.layers:
            x = layer(self.cos, self.sin, x, mem, mem_pos, ptrs, ptr_pos)
        x = m.memory_attention.norm(x)
        return x.permute(0, 2, 1).reshape(1, C, FEAT, FEAT)


class MemoryAttentionFixed(MemoryAttention):
    # The same with a fixed number of memories and pointers (for Core ML, which
    # needs fixed shapes): those not given are marked 0 in memory_valid /
    # pointer_valid and masked out of the attention.
    def forward(self, features, memory, memory_slot, memory_valid, pointers, pointer_offsets, pointer_valid):
        m = self.m
        curr = features.flatten(2).permute(0, 2, 1)
        mem = memory.flatten(2).permute(0, 2, 1)
        tpos = m.maskmem_tpos_enc.reshape(-1, MEM)[memory_slot]
        mem_pos = (self.memory_pos + tpos.unsqueeze(1)).reshape(1, -1, MEM)
        mem = mem.reshape(1, -1, MEM)
        ptr_pos = m.obj_ptr_tpos_proj(S.sine_pe_1d(pointer_offsets, C))
        ptrs = pointers.reshape(-1, C // MEM, MEM).reshape(1, -1, MEM)
        ptr_pos = ptr_pos.repeat_interleave(C // MEM, dim=0).unsqueeze(0)
        bias = torch.cat([(memory_valid - 1.0).repeat_interleave(FEAT * FEAT), (pointer_valid - 1.0).repeat_interleave(C // MEM)]) * 1.0e4
        bias = bias.reshape(1, 1, -1)
        x = curr + 0.1 * self.vision_pos
        for layer in m.memory_attention.layers:
            x = layer(self.cos, self.sin, x, mem, mem_pos, ptrs, ptr_pos, bias)
        x = m.memory_attention.norm(x)
        return x.permute(0, 2, 1).reshape(1, C, FEAT, FEAT)


FIXED_MEMORIES, FIXED_POINTERS = 10, 20


def main():
    os.makedirs(out_dir, exist_ok=True)
    torch.manual_seed(0)
    image = torch.rand(1, 3, SIZE, SIZE)
    with torch.no_grad():
        enc = Encoder().eval()
        vision, high0, high1 = enc(image)
        torch.onnx.export(enc, (image,), f"{out_dir}/encoder.onnx", input_names=["image"],
                          output_names=["features", "high0", "high1"], opset_version=17, dynamo=False)
        dec = Decoder().eval()
        points = torch.tensor([[[500.0, 400.0], [300.0, 600.0]]])
        labels = torch.tensor([[1.0, 0.0]])
        mask = torch.zeros(1, 1, LOW, LOW)
        torch.onnx.export(dec, (vision, high0, high1, points, labels, mask, torch.zeros(1), torch.zeros(1)),
                          f"{out_dir}/decoder.onnx",
                          input_names=["features", "high0", "high1", "points", "labels", "mask_input", "has_mask", "with_memory"],
                          output_names=["masks", "iou", "pointers", "object_score"],
                          dynamic_axes={"points": {1: "points"}, "labels": {1: "points"}},
                          opset_version=17, dynamo=False)
        menc = MemoryEncoder().eval()
        torch.onnx.export(menc, (vision, mask, torch.ones(1), torch.ones(1, 1)), f"{out_dir}/memory_encoder.onnx",
                          input_names=["features", "mask", "binarize", "object_score"], output_names=["memory"],
                          opset_version=17, dynamo=False)
        matt = MemoryAttention().eval()
        memory = torch.randn(3, MEM, FEAT, FEAT)
        slots = torch.tensor([6, 0, 1], dtype=torch.int64)
        ptrs = torch.randn(5, C)
        offsets = torch.tensor([0.0, 1.0, 2.0, 3.0, 4.0]) / 15.0
        torch.onnx.export(matt, (vision, memory, slots, ptrs, offsets), f"{out_dir}/memory_attention.onnx",
                          input_names=["features", "memory", "memory_slot", "pointers", "pointer_offsets"],
                          output_names=["conditioned"],
                          dynamic_axes={"memory": {0: "frames"}, "memory_slot": {0: "frames"},
                                        "pointers": {0: "pointers"}, "pointer_offsets": {0: "pointers"}},
                          opset_version=17, dynamo=False)
        fixed = MemoryAttentionFixed().eval()
        fm = torch.randn(FIXED_MEMORIES, MEM, FEAT, FEAT)
        fslots = torch.tensor([6, 0, 1, 2, 3, 4, 5, 6, 6, 6], dtype=torch.int64)
        fvalid = torch.tensor([1, 1, 1, 0, 0, 0, 0, 0, 0, 0], dtype=torch.float32)
        fp = torch.randn(FIXED_POINTERS, C)
        foff = torch.arange(FIXED_POINTERS, dtype=torch.float32) / 15.0
        fpvalid = (torch.arange(FIXED_POINTERS) < 5).float()
        # (Masked out, the padding changes nothing: the same as the three memories and five pointers alone.)
        a = fixed(vision, fm, fslots, fvalid, fp, foff, fpvalid)
        b = matt(vision, fm[:3], fslots[:3], fp[:5], foff[:5])
        print("fixed vs dynamic max difference:", float((a - b).abs().max()))
        torch.onnx.export(fixed, (vision, fm, fslots, fvalid, fp, foff, fpvalid), f"{out_dir}/memory_attention_fixed.onnx",
                          input_names=["features", "memory", "memory_slot", "memory_valid", "pointers", "pointer_offsets", "pointer_valid"],
                          output_names=["conditioned"], opset_version=17, dynamo=False)
        print("exported")


if __name__ == "__main__":
    main()
