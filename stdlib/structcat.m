function r = structcat (dim, varargin)
  % (Forge struct) concatenate structures along DIM; missing fields get [] (or DEFAULT)
  if (nargin < 1)
    print_usage ();
  end
  dflt = [];
  args = varargin;
  if (! isempty (args) && ! isstruct (args{1}))
    dflt = args{1};
    args = args(2:end);
  end
  if (isempty (args))
    r = struct ([]);
    r = reshape (r, 0, 0);
    return;
  end
  names = {};
  for k = 1:numel (args)
    f = fieldnames (args{k});
    for j = 1:numel (f)
      if (! any (strcmp (names, f{j})))
        names{end+1} = f{j};
      end
    end
  end
  for k = 1:numel (args)
    a = args{k};
    for j = 1:numel (names)
      if (! isfield (a, names{j}))
        if (isempty (a))
          a = setfield_empty (a, names{j});
        else
          [a.(names{j})] = deal (dflt);
        end
      end
    end
    args{k} = orderfields (a, names);
  end
  r = cat (dim, args{:});
end

function a = setfield_empty (a, name)
  % add field NAME to an empty structure array, keeping its size
  f = [fieldnames(a); {name}];
  a = reshape (cell2struct (cell (numel (f), 0), f, 1), size (a));
end
