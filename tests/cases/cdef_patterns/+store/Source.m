classdef (Abstract) Source < handle
  properties
    unit = '';
    info = struct();
    meta
  end
  methods
    function obj = Source(unit, info)
      if nargin < 1, unit = ''; end
      if nargin < 2, info = struct(); end
      obj.unit = unit;
      obj.info = info;
      obj.meta = struct();
    end
    function r = kind(obj)
      error('Source:abstract', 'not implemented');
    end
    function v = lookup(obj, key)
      v = obj.meta.(key);
    end
    function register(obj, key, value)
      obj.meta.(key) = value;
    end
    function note(obj, idx, text)
      slot = sprintf('n%d', idx);
      obj.info.(slot) = struct('text', text, 'len', numel(text));
    end
  end
end
