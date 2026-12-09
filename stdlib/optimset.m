function retval = optimset (varargin)
  % optimset ()                  list the known options (or a struct of them, all [])
  % optimset ("fname")           fname ("defaults")
  % optimset (old, new)          merge two option structs (empty fields of NEW are ignored)
  % optimset ([old,] name, value, ...)
  opts = __all_opts__ ();
  check = ! isempty (opts);
  n = nargin;
  if (n == 0)
    if (nargout == 0)
      printf ("\nAll possible optimization options:\n\n");
      printf ("  %s\n", opts{:});
      printf ("\n");
    else
      retval = cell2struct (repmat ({[]}, size (opts)), opts, 2);
    end
  elseif (n == 1 && ischar (varargin{1}))
    try
      retval = feval (varargin{1}, "defaults");
    catch
      error ("optimset: no defaults for function '%s'", varargin{1});
    end
  elseif (n == 2 && isstruct (varargin{1}) && isstruct (varargin{2}))
    retval = merge_opts (opts, varargin{1}, varargin{2}, check, false);
  elseif (mod (n, 2) == 1 && isstruct (varargin{1}))
    p = reshape (varargin(2:end), 2, []);
    retval = merge_opts (opts, varargin{1}, cell2struct (p(2,:), p(1,:), 2), check, true);
  elseif (mod (n, 2) == 0)
    p = reshape (varargin, 2, []);
    retval = merge_opts (opts, struct (), cell2struct (p(2,:), p(1,:), 2), check, true);
  else
    print_usage ();
  end
end

function s = merge_opts (opts, s, new, check, keepempty)
  keys = fieldnames (new);
  for k = 1:numel (keys)
    key = keys{k};
    val = new.(key);
    if (check)
      hit = strncmpi (opts, key, length (key));
      m = sum (hit);
      if (m == 1)
        key = opts{hit};
      elseif (m == 0)
        warning ("optimset: unrecognized option: '%s'", key);
      else
        fmt = sprintf ("optimset: ambiguous option: '%%s' (%s%%s)", repmat ("%s, ", 1, m - 1));
        error (fmt, key, opts{hit});
      end
    end
    if (keepempty || ! isempty (val))
      s.(key) = val;
    end
  end
end
