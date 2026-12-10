classdef V3
  properties
    x = 0;
  end
  methods
    function obj = V3(v)
      if nargin >= 1, obj.x = v; end
    end
  end
end
