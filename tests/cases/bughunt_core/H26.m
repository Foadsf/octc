classdef H26 < handle
  properties
    x = 0;
  end
  methods
    function obj = H26(v)
      if nargin >= 1, obj.x = v; end
    end
  end
end
