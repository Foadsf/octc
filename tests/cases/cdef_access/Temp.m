classdef Temp
  properties
    celsius = 0;
  end
  properties (Dependent)
    fahrenheit
    kelvin
  end
  properties (Constant)
    ABS_ZERO = -273.15;
  end
  methods
    function obj = Temp(c)
      if nargin
        obj.celsius = c;
      end
    end
    function obj = set.celsius(obj, v)
      if any(v < Temp.ABS_ZERO)
        error('Temp:range', 'below absolute zero: %g', min(v));
      end
      obj.celsius = v;
    end
    function f = get.fahrenheit(obj)
      f = obj.celsius * 9 / 5 + 32;
    end
    function obj = set.fahrenheit(obj, f)
      obj.celsius = (f - 32) * 5 / 9;
    end
    function k = get.kelvin(obj)
      k = obj.celsius - Temp.ABS_ZERO;
    end
  end
end
