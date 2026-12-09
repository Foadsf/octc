classdef Top3 < Mid3
  properties
    data = struct('a', struct('b', 1), 'v', [1 2 3]);
    grid = zeros(2, 3);
    names = {};
  end
  methods
    function obj = Top3(varargin)
      obj = obj@Mid3(7);
      obj.log{end+1} = 'Top3';
      obj.tag = 'top';
    end
    function s = who(obj)
      s0 = who@Mid3(obj);
      s = ['Top3>' s0];
    end
    function [a, b] = pair(obj)
      a = obj.level;
      b = obj.tag;
    end
    function varargout = spread(obj, n)
      for k = 1:max(n, nargout)
        varargout{k} = k * obj.level;
      end
    end
    function obj = push(obj, name)
      obj.names{end+1} = name;
      obj.data.v(end+1) = numel(obj.names);
    end
    function n = count(obj)
      n = numel(obj.names);
    end
    function obj = setgrid(obj, r, v)
      obj.grid(r, :) = v;
    end
  end
  methods (Static)
    function r = make()
      r = Top3();
    end
  end
end
