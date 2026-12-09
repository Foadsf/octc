classdef Node < handle
  % handle base class with a getter/setter and an abstract-ish interface
  properties
    name = 'node';
    value = 0;
    children = {};
  end
  properties (Dependent)
    label
  end
  properties (SetAccess = private)
    created = 0;
  end
  methods
    function obj = Node(name, value)
      if nargin >= 1, obj.name = name; end
      if nargin >= 2, obj.value = value; end
      obj.created = Node.tick();
    end
    function set.value(obj, v)
      if ~isnumeric(v)
        error('Node:type', 'value must be numeric');
      end
      obj.value = v;
    end
    function s = get.label(obj)
      s = sprintf('%s=%g', obj.name, obj.value);
    end
    function add(obj, child)
      obj.children{end+1} = child;
    end
    function n = count(obj)
      n = 1;
      for k = 1:numel(obj.children)
        n = n + obj.children{k}.count();
      end
    end
    function r = kind(obj)
      r = 'node';
    end
    function r = describe(obj)
      r = sprintf('%s:%s', obj.kind(), obj.label);
    end
    function varargout = multi(obj, n)
      for k = 1:n
        varargout{k} = obj.value * k;
      end
    end
  end
  methods (Static)
    function n = tick()
      persistent counter;
      if isempty(counter), counter = 0; end
      counter = counter + 1;
      n = counter;
    end
  end
end
