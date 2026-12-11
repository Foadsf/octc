classdef V28
  properties
    x = 0;
  end
  methods
    function obj = V28(v)
      if nargin >= 1, obj.x = v; end
    end
    function set.x(obj, v)
    end
  end
end
