import importlib.util
import io

import contourpy
import kiwisolver
import numpy
import matplotlib
from PIL import Image

assert importlib.util.find_spec("pip") is None
assert importlib.util.find_spec("ensurepip") is None
assert matplotlib.get_backend().lower() == "agg"
from matplotlib import pyplot

values = numpy.arange(5)
assert values.sum() == 10
captured = []


def capture_open_figures(*_args, **_kwargs):
    for number in pyplot.get_fignums():
        image = io.BytesIO()
        pyplot.figure(number).savefig(image, format="png", dpi=96, bbox_inches="tight")
        captured.append(image.getvalue())
        pyplot.close(number)


pyplot.show = capture_open_figures
pyplot.plot(values, values * values)
pyplot.show()
pyplot.plot(values, values + 1)
capture_open_figures()
assert len(captured) == 2
assert all(image.startswith(b"\x89PNG\r\n\x1a\n") for image in captured)
assert not pyplot.get_fignums()
assert contourpy.contour_generator(z=numpy.array([[0, 1], [1, 0]])).lines(0.5)
assert kiwisolver.Variable("x").name() == "x"
jpeg = io.BytesIO()
Image.new("RGB", (4, 4), "red").save(jpeg, format="JPEG")
jpeg.seek(0)
assert Image.open(jpeg).convert("RGB").size == (4, 4)
print("NumPy and headless Matplotlib smoke test passed")
