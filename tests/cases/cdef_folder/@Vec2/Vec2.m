classdef Vec2
  properties
    x = 0;
    y = 0;
  end
  methods
    function obj = Vec2(x, y)
      if nargin == 2
        obj.x = x;
        obj.y = y;
      end
    end
    r = len(obj)
    r = scale(obj, k)
    r = plus(a, b)
    disp(obj)
  end
  methods (Static)
    r = unit()
  end
end
