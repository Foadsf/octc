classdef (Abstract) Shape < handle
  properties
    name = 'shape';
  end
  methods
    function obj = Shape(name)
      if nargin > 0
        obj.name = name;
      end
    end
    function s = summary(obj)
      s = sprintf('%s: area=%.3f perimeter=%.3f', obj.name, obj.area(), obj.perimeter());
    end
  end
  methods
    function a = area(obj)
      error('Shape:abstract', 'area not implemented for %s', obj.name);
    end
    function p = perimeter(obj)
      error('Shape:abstract', 'perimeter not implemented for %s', obj.name);
    end
  end
end
