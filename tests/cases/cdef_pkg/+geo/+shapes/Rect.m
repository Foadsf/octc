classdef Rect < geo.Shape
  properties
    w = 1;
    h = 1;
  end
  methods
    function obj = Rect(w, h)
      obj = obj@geo.Shape('rect');
      obj.w = w;
      obj.h = h;
    end
    function a = area(obj)
      a = obj.w * obj.h;
    end
    function p = perimeter(obj)
      p = 2 * (obj.w + obj.h);
    end
  end
end
