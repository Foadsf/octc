function c = fields2cell (s, names)
  % (Forge struct) like struct2cell, restricted to the fields NAMES (in that order)
  if (nargin != 2)
    print_usage ();
  end
  if (ischar (names))
    names = {names};
  end
  if (! all (isfield (s, names)))
    error ("fields2cell: some fields not present");
  end
  n = numel (names);
  c = cell ([n, size(s)]);
  m = numel (s);
  for k = 1:n
    for e = 1:m
      c{k + (e - 1) * n} = s(e).(names{k});
    end
  end
end
