classdef Base3
  properties
    tag = 'base';
    log = {};
  end
  methods
    function obj = Base3(varargin)
      obj.log{end+1} = 'Base3';
      if nargin > 0
        obj.tag = varargin{1};
      end
    end
    function obj = note(obj, msg)
      obj.log{end+1} = msg;
    end
    function s = who(obj)
      s = ['Base3/' obj.tag];
    end
    function r = twice(obj, x)
      r = 2 * x;
    end
  end
end
