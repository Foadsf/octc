% nthargout
1;
function show (label, n, f, varargin)
  o = cell (1, n);
  try
    [o{:}] = f (varargin{:});
    for k = 1:n
      pr (sprintf ("%s <%d>", label, k), o{k});
    end
  catch e
    printf ("%s error <%s>: %s\n", label, e.identifier, first_line (e.message));
  end
end
function s = first_line (s)
  s = regexprep (s, '(\.  Correct usage is:)?\n.*$', '');
end
function pr (label, x)
  if (iscell (x))
    printf ("%s cell [%s]\n", label, num2str (size (x)));
    for k = 1:numel (x)
      pr (sprintf ("%s{%d}", label, k), x{k});
    end
  elseif (ischar (x))
    printf ("%s char, double-quoted %d [%s]:", label, is_dq_string (x), num2str (size (x)));
    printf (" %d", double (x));
    if (all (double (x(:)) < 128))
      printf (" |%s|", strrep (x, "\0", "<nul>"));
    end
    printf ("\n");
  elseif (isnumeric (x) || islogical (x))
    printf ("%s %s [%s]:", label, class (x), num2str (size (x)));
    printf (" %.10g", x);
    printf ("\n");
  else
    printf ("%s ", label);
    disp (class (x));
  end
end
show ("nth max", 1, @nthargout, 2, @max, [1 5 3]);
show ("nth str", 1, @nthargout, 2, "max", [1 5 3]);
show ("nth [1 2]", 1, @nthargout, [1 2], @max, [1 5 3]);
show ("nth [2 1]", 1, @nthargout, [2 1], @size, ones (2, 3));
show ("nth ntot", 1, @nthargout, 2, 3, @size, ones (2, 3, 4));
show ("nth ntot2", 1, @nthargout, 2, 2, @size, ones (2, 3, 4));
show ("nth 0", 1, @nthargout, 0, @max, 1);
show ("nth 1.5", 1, @nthargout, 1.5, @max, 1);
show ("nth nofunc", 1, @nthargout, 1, 2, 3);
show ("nth none", 1, @nthargout);
show ("nth 1", 1, @nthargout, 1);
show ("nth anon", 1, @nthargout, 1, @(x) x + 1, 4);
show ("nth noargs", 1, @nthargout, 1, @pi);
show ("nth cell", 1, @nthargout, [3 1], @size, ones (2, 3, 4));
show ("nth neg", 1, @nthargout, -1, @max, 1);
show ("nth anon2", 1, @nthargout, 2, @(x) max (x), [1 7 3]);
show ("nth ntot vec", 1, @nthargout, 1, [2 3], @size, 1);
show ("nth ntot 1.5", 1, @nthargout, 1, 1.5, @size, 1);
show ("nth ntot 0", 1, @nthargout, 1, 0, @size, 1);
show ("nth col", 1, @nthargout, [1;2], @size, ones (2, 3));
show ("nth 2x", 1, @nthargout, [1 1], @size, ones (2, 3));
show ("nth cellfun", 1, @nthargout, 2, @cellfun, @max, {[1 5 3], [7 2]});
show ("nth single", 1, @nthargout, single (2), @max, [1 5 3]);
show ("nth int", 1, @nthargout, int8 (2), @max, [1 5 3]);
show ("nth true", 1, @nthargout, true, @max, [1 5 3]);
