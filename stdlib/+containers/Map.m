classdef Map < handle
  % containers.Map: values stored under text or numeric keys. The entries themselves are kept, sorted by key,
  % by the __map_*__ functions of the runtime (octrt_lang.c).
  properties
    KeyType = 'char';
    ValueType = 'any';
  end
  properties (Dependent)
    Count
  end
  properties
    map
    numeric_keys
  end

  methods
    function this = Map (varargin)
      n = numel (varargin);
      uniform = [];
      if (n == 0)
        __map_init__ (this, "char", "any", {}, {});
        return;
      elseif (n == 4 && ! strcmpi (varargin{3}, "UniformValues"))
        [kt, vt] = containers.Map.types (varargin);
        __map_init__ (this, kt, vt, {}, {});
        return;
      elseif (n == 4)
        uniform = varargin{4};
        if (! (islogical (uniform) || isnumeric (uniform)) || ! isscalar (uniform))
          error ("containers.Map: 'UniformValues' must be a logical scalar");
        end
      elseif (n != 2)
        error ("containers.Map: incorrect number of inputs specified");
      end
      keys = varargin{1};
      vals = varargin{2};
      if (isnumeric (keys) || islogical (keys))
        keys = num2cell (keys);
      elseif (! iscell (keys))
        keys = {keys};
      end
      if (! iscell (vals))
        if ((isnumeric (vals) || islogical (vals)) && numel (keys) != 1)
          vals = num2cell (full (vals));
        else
          vals = {vals};
        end
      end
      if (numel (keys) != numel (vals))
        error ("containers.Map: the number of keys and values must match");
      elseif (isempty (keys))
        __map_init__ (this, "double", "any", {}, {});
        return;
      end
      kt = containers.Map.keytype (keys);
      vt = containers.Map.valuetype (vals, uniform);
      __map_init__ (this, kt, vt, keys, vals);
    end

    function n = get.Count (this)
      n = uint64 (numel (this.map.vals));
    end
    function set.Count (this, v)
      containers.Map.readonly ();
    end
    function set.KeyType (this, v)
      containers.Map.readonly ();
    end
    function set.ValueType (this, v)
      containers.Map.readonly ();
    end
    function set.map (this, v)
      containers.Map.readonly ();
    end
    function set.numeric_keys (this, v)
      containers.Map.readonly ();
    end

    function k = keys (this)
      k = this.map.keys;
      if (! iscell (k))
        k = num2cell (k);
      end
    end

    function v = values (this, keySet)
      if (nargin < 2)
        v = this.map.vals;
        return;
      elseif (! iscell (keySet))
        error ("containers.Map: input argument 'keySet' must be a cell");
      end
      at = __map_find__ (this, keySet);
      miss = find (at(:) == 0, 1);
      if (! isempty (miss))
        error ("containers.Map: key <%s> does not exist", containers.Map.text (keySet{miss}));
      end
      v = reshape (this.map.vals(at(:)), size (keySet));
    end

    function tf = isKey (this, keySet)
      tf = __map_find__ (this, keySet) > 0;
    end

    function this = remove (this, keySet)
      if (nargin < 2)
        error ("containers.Map: input argument 'KeySet' is missing");
      end
      __map_remove__ (this, keySet);
    end

    function n = length (this)
      n = numel (this.map.vals);
    end

    function tf = isempty (this)
      tf = numel (this.map.vals) == 0;
    end

    function varargout = size (this, dim)
      sz = [numel(this.map.vals), 1];
      if (nargin > 1)
        sz(end+1:max (dim)) = 1;
        varargout{1} = sz(dim);
      elseif (nargout < 2)
        varargout{1} = sz;
      else
        varargout = [num2cell(sz), repmat({1}, 1, nargout - 2)];
      end
    end

    function disp (this)
      printf ("  containers.Map object with properties:\n\n");
      printf ("    Count     : %d\n    KeyType   : %s\n    ValueType : %s\n\n", numel (this.map.vals), this.KeyType, this.ValueType);
    end

    function v = subsref (this, s)
      % reached for m(key), m{...} and names that are neither a property nor a method
      switch (s(1).type)
        case "()"
          key = containers.Map.onekey (this, s(1).subs);
          at = __map_find__ (this, key);
          if (at == 0)
            error ("containers.Map: specified key <%s> does not exist", containers.Map.text (key));
          end
          v = this.map.vals{at};
        case "{}"
          error ("containers.Map: only '()' indexing is supported");
        otherwise
          error ("containers.Map: unknown property '%s'", s(1).subs);
      end
    end

    function this = subsasgn (this, s, val)
      if (numel (s) > 1)
        error ("containers.Map: only one level of indexing is supported");
      elseif (strcmp (s.type, "{}"))
        error ("containers.Map: only '()' indexing is supported for assigning values");
      elseif (strcmp (s.type, "."))
        containers.Map.readonly ();
      end
      key = containers.Map.onekey (this, s.subs);
      vt = this.ValueType;
      if (! strcmp (vt, "any"))
        if (strcmp (vt, "char"))
          ok = ischar (val);
        else
          ok = (isnumeric (val) || islogical (val)) && isscalar (val);
        end
        if (! ok)
          error ("containers.Map: specified value type does not match the type of this container");
        end
        if (! strcmp (vt, class (val)))
          val = feval (vt, val);
        end
      end
      __map_set__ (this, key, val);
    end

    function m = vertcat (varargin)
      k = v = {};
      if (! all (cellfun (@(x) isa (x, "containers.Map"), varargin)))
        error ("containers.Map: a map can only be concatenated with maps");
      end
      for i = 1:numel (varargin)
        if (i > 1 && varargin{i}.numeric_keys != varargin{1}.numeric_keys)
          error ("containers.Map: cannot concatenate maps with numeric and string keys");
        end
        k = [k, keys(varargin{i})];
        v = [v, values(varargin{i})];
      end
      m = containers.Map (k, v);
    end

    function m = horzcat (varargin)
      warning ("containers.Map: horizontal concatenation is an Octave-only feature");
      m = vertcat (varargin{:});
    end
  end

  methods (Static, Access = private)
    function readonly ()
      error ("containers.Map: properties are read-only");
    end

    function key = onekey (this, subs)
      if (isempty (subs))
        error ("containers.Map: no key specified");
      end
      key = subs{1};
      if (this.numeric_keys)
        ok = (isnumeric (key) || islogical (key)) && isscalar (key);
      else
        ok = ischar (key);
      end
      if (! ok)
        error ("containers.Map: specified key type does not match the type of this container");
      end
    end

    function s = text (key)
      if (ischar (key))
        s = key;
      else
        s = strtrim (disp (key));
      end
    end

    function [kt, vt] = types (args)
      kt = "char";
      vt = "any";
      for i = [1, 3]
        if (strcmpi (args{i}, "KeyType"))
          kt = args{i+1};
        elseif (strcmpi (args{i}, "ValueType"))
          vt = args{i+1};
        else
          error ("containers.Map: missing parameter name 'KeyType' or 'ValueType'");
        end
      end
      if (! any (strcmp (kt, {"char", "double", "single", "int32", "uint32", "int64", "uint64"})))
        error ("containers.Map: unsupported KeyType");
      elseif (! any (strcmp (vt, {"any", "char", "logical", "double", "single", "int8", "uint8", "int16", "uint16", ...
                                  "int32", "uint32", "int64", "uint64"})))
        error ("containers.Map: unsupported ValueType");
      end
    end

    function kt = keytype (keys)
      cls = unique (cellfun (@class, keys(:), "UniformOutput", false));
      if (numel (cls) == 1 && strcmp (cls{1}, "char"))
        kt = 'char';
        return;
      end
      num = cellfun (@(k) isnumeric (k) || islogical (k), keys);
      if (numel (cls) > 1 && ! all (num(:)))
        error ("containers.Map: when using multiple key types, all types must be numeric");
      elseif (! all (num(:)) || ! all (cellfun (@(k) isreal (k) && isscalar (k), keys)(:)))
        error ("containers.Map: keys must be real scalar numeric values or char vectors");
      end
      if (numel (cls) == 1 && any (strcmp (cls{1}, {"double", "single", "int32", "uint32", "int64", "uint64"})))
        kt = cls{1};
      else
        kt = 'double';
        if (numel (cls) > 1)
          warning ("containers.Map: all keys will be converted to double");
        end
      end
    end

    function vt = valuetype (vals, uniform)
      cls = unique (cellfun (@class, vals(:), "UniformOutput", false));
      one = numel (cls) == 1;
      num = one && (isnumeric (vals{1}) || islogical (vals{1}));
      scalars = num && all (cellfun (@isscalar, vals)(:));
      if (! isempty (uniform) && uniform && (! one || (num && ! scalars)))
        error ("containers.Map: when 'UniformValues' is true, all values must be scalars of the same data type");
      end
      if ((isempty (uniform) || uniform) && (scalars || (one && strcmp (cls{1}, "char"))))
        vt = cls{1};
      else
        vt = "any";
      end
    end
  end
end
