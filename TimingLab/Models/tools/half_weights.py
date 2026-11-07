# Stores an ONNX model's large float weights as float16 (half the file), each
# cast back to float32 as the model loads (ONNX Runtime folds the casts away,
# so it runs in float32 as before). Usage: python -I half_weights.py <in.onnx> <out.onnx>
import sys

import numpy as np
import onnx
from onnx import helper, numpy_helper

src, dst = sys.argv[1], sys.argv[2]
model = onnx.load(src)
graph = model.graph
casts = []
kept = []
for init in graph.initializer:
    if init.data_type != onnx.TensorProto.FLOAT or int(np.prod(init.dims)) < 1024:
        kept.append(init)
        continue
    array = numpy_helper.to_array(init)
    half_name = init.name + "_fp16"
    kept.append(numpy_helper.from_array(array.astype(np.float16), half_name))
    casts.append(helper.make_node("Cast", [half_name], [init.name], to=onnx.TensorProto.FLOAT, name=init.name + "_cast"))
del graph.initializer[:]
graph.initializer.extend(kept)
nodes = list(graph.node)
del graph.node[:]
graph.node.extend(casts + nodes)
onnx.checker.check_model(model)
onnx.save(model, dst)
print(dst, len(casts), "weights halved")
