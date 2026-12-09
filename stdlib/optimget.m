function v = optimget (options, name, default)
  % value of option NAME (case-insensitive, unique abbreviations allowed); DEFAULT or [] when unset
  if (nargin < 2 || ! isstruct (options) || ! ischar (name))
    print_usage ();
  end
  opts = __all_opts__ ();
  hit = strncmpi (opts, name, length (name));
  m = sum (hit);
  if (m == 1)
    name = opts{hit};
  elseif (m == 0)
    warning ("optimget: unrecognized option: '%s'", name);
  else
    fmt = sprintf ("optimget: ambiguous option: '%%s' (%s%%s)", repmat ("%s, ", 1, m - 1));
    error (fmt, name, opts{hit});
  end
  if (isfield (options, name) && ! isempty (options.(name)))
    v = options.(name);
  elseif (nargin > 2)
    v = default;
  else
    v = [];
  end
end
