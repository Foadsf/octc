classdef Table < store.Source
  properties
    values
    labels = {};
  end
  methods
    function obj = Table(values, unit, info)
      if nargin < 3, info = struct(); end
      if nargin < 2, unit = ''; end
      obj@store.Source(unit, info);
      obj.values = values;
    end
    function r = kind(obj)
      r = 'table';
    end
    function v = at(obj, varargin)
      v = obj.values(varargin{:});
    end
    function r = total(obj)
      r = store.ops.Reduce.sum_all(obj);
    end
    function r = scaled(obj, k)
      r = store.Table(obj.values * k, obj.unit, obj.info);
    end
  end
end
