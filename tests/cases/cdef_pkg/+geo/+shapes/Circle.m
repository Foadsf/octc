classdef Circle < geo.Shape
  properties
    radius = 1;
  end
  properties (Constant)
    KIND = 'round';
  end
  methods
    function obj = Circle(r)
      obj@geo.Shape('circle');
      if nargin > 0
        obj.radius = r;
      end
    end
    function a = area(obj)
      a = pi * obj.radius^2;
    end
    function p = perimeter(obj)
      p = 2 * pi * obj.radius;
    end
  end
  methods (Static)
    function c = unit()
      c = geo.shapes.Circle(1);
    end
    function r = scaled(k)
      r = geo.util.twice(k);
    end
  end
end
