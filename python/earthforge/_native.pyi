class GeographicPoint:
    longitude_rad: float
    latitude_rad: float
    def __init__(self, longitude_rad: float, latitude_rad: float) -> None: ...

class MapCamera:
    center: GeographicPoint
    zoom_level: float
    bearing_rad: float
    pitch_rad: float
    def __init__(self, center: GeographicPoint, zoom_level: float,
                 bearing_rad: float, pitch_rad: float) -> None: ...

class Viewport:
    width_px: int
    height_px: int
    def __init__(self, width_px: int, height_px: int) -> None: ...

def valid_point(point: GeographicPoint) -> bool: ...
def ground_metres_per_pixel(view: MapCamera) -> float: ...
