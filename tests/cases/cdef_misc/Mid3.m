classdef Mid3 < Base3
  properties
    level = 1;
  end
  methods
    function obj = Mid3(lvl)
      obj.log{end+1} = 'Mid3';
      if nargin > 0
        obj.level = lvl;
      end
    end
    function s = who(obj)
      s0 = who@Base3(obj);
      s = ['Mid3>' s0];
    end
  end
end
