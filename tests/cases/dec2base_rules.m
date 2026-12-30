% dec2base: bases, symbols, lengths, fractions, cells, messages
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
show ("d2b", 1, @dec2base, 123, 3);
show ("d2b 0", 1, @dec2base, 0, 3);
show ("d2b vec", 1, @dec2base, [1 2;30 40], 16);
show ("d2b len", 1, @dec2base, 5, 2, 8);
show ("d2b len short", 1, @dec2base, 123, 2, 3);
show ("d2b sym", 1, @dec2base, 123, "aei");
show ("d2b sym len", 1, @dec2base, 5, "ab", 6);
show ("d2b symdup", 1, @dec2base, 5, "aba");
show ("d2b symsp", 1, @dec2base, 5, "a b");
show ("d2b base1", 1, @dec2base, 5, 1);
show ("d2b base37", 1, @dec2base, 5, 37);
show ("d2b base36", 1, @dec2base, [35 36 1295], 36);
show ("d2b base2.5", 1, @dec2base, 5, 2.5);
show ("d2b cell", 1, @dec2base, {1, 2; 3, 14}, 3);
show ("d2b str", 1, @dec2base, "a", 16);
show ("d2b empty", 1, @dec2base, [], 3);
show ("d2b none", 1, @dec2base);
show ("d2b 1", 1, @dec2base, 5);
show ("d2b int8", 1, @dec2base, int8 (100), 3);
show ("d2b uint64", 1, @dec2base, uint64 (100), 10);
show ("d2b single", 1, @dec2base, single (100), 3);
show ("d2b true", 1, @dec2base, true, 3);
show ("d2b big", 1, @dec2base, 2^52, 10);
show ("d2b 2^53", 1, @dec2base, 2^53, 10);
show ("d2b flint", 1, @dec2base, flintmax - 1, 16);
show ("d2b 2^60", 1, @dec2base, 2^60, 10);
show ("d2b frac", 1, @dec2base, 0.5, 2);
show ("d2b frac2", 1, @dec2base, 5.25, 2);
show ("d2b frac3", 1, @dec2base, 0.1, 3);
show ("d2b frac len", 1, @dec2base, 5.25, 2, 6);
show ("d2b frac decimals", 1, @dec2base, 5.25, 2, 6, 5);
show ("d2b frac dec1", 1, @dec2base, 5.25, 2, 6, 1);
show ("d2b fracvec", 1, @dec2base, [1.5 20.25], 4);
show ("d2b mix", 1, @dec2base, [1 20.25], 4);
show ("d2b int dec", 1, @dec2base, 5, 2, 6, 3);
show ("d2b len -1", 1, @dec2base, 5, 2, -1);
show ("d2b len 1.5", 1, @dec2base, 5, 2, 1.5);
show ("d2b len 0", 1, @dec2base, 5, 2, 0);
show ("d2b len []", 1, @dec2base, 5, 2, []);
show ("d2b len vec", 1, @dec2base, 5, 2, [1 2]);
show ("d2b dec bad", 1, @dec2base, 5.5, 2, 3, -1);
show ("d2b sym frac", 1, @dec2base, 5.5, "ab");
show ("d2b 5args", 1, @dec2base, 5, 2, 3, 4, 5);
show ("d2b base []", 1, @dec2base, 5, []);
show ("d2b base vec", 1, @dec2base, 5, [2 3]);
show ("d2b cplx", 1, @dec2base, 1+2i, 3);
show ("d2b struct", 1, @dec2base, struct (), 3);
show ("d2b 3d", 1, @dec2base, reshape (1:4, 1, 2, 2), 3);
show ("d2b col0", 1, @dec2base, zeros (0, 3), 3);
show ("d2b sym col", 1, @dec2base, 5, ["a";"b"]);
show ("d2b sym sq", 1, @dec2base, 5, 'xy');
show ("d2b 0.1 10", 1, @dec2base, 0.1, 10);
show ("d2b pi", 1, @dec2base, pi, 16);
show ("d2b 1/3", 1, @dec2base, 1/3, 3);
show ("d2b small", 1, @dec2base, 1e-5, 10);
show ("d2b pow", 1, @dec2base, [8 9 26 27 80 81 242 243], 3);
show ("d2b pow10", 1, @dec2base, [9 10 99 100 999 1000 999999 1e6], 10);
show ("d2b pow5", 1, @dec2base, [124 125], 5);
show ("d2b cellempty", 1, @dec2base, {}, 3);
show ("d2b sgl frac", 1, @dec2base, single (0.1), 2);
show ("d2b sym dig", 1, @dec2base, 10, "0123456789");
show ("d2b symnul", 1, @dec2base, 5, "a\tb");
show ("d2b base neg", 1, @dec2base, 5, -2);
show ("d2b base cell", 1, @dec2base, 5, {2});
show ("d2b base true", 1, @dec2base, 5, true);
show ("dd1", 1, @dec2base, 0.1, 3, 0, 5);
show ("dd2", 1, @dec2base, [0.5 20.25], 4, 0, 3);
show ("dd3", 1, @dec2base, 5.5, "ab", 0, 4);
show ("dd4", 1, @dec2base, 5.5, 2, 0, 0);
show ("dd6", 1, @dec2base, pi, 10, 3, 8);
show ("dd7", 1, @dec2base, 0.999, 10, 0, 2);
show ("dd9", 1, @dec2base, 5.5, 2, 0, []);
show ("dd10", 1, @dec2base, 2.75, 16, 0, 2);
show ("dd11", 1, @dec2base, single (0.1), 10, 0, 12);
show ("dd12", 1, @dec2base, 5.5, 2, [], 2);
show ("dd13", 1, @dec2base, 0.3, 10, 0, 20);
show ("dd14", 1, @dec2base, 0.7, 10, 0, 3);
show ("dd15", 1, @dec2base, 1/3, 3, 1, 6);
show ("dd17", 1, @dec2base, 0.29, 10, 0, 2);
show ("dd18", 1, @dec2base, [1 2], "a b");
show ("dd19", 1, @dec2base, 5, "a a");
show ("dd20", 1, @dec2base, single (16777216), 10);
show ("dd21", 1, @dec2base, 1.999999999999, 10);
show ("dd22", 1, @dec2base, uint8 (255), 16, 4, 2);
show ("dd23", 1, @dec2base, {}, 1);
show ("dd24", 1, @dec2base, "a", 1);
show ("dd25", 1, @dec2base, 5, 2, NaN);
show ("dd26", 1, @dec2base, 5, 2, 3.0);
show ("dd27", 1, @dec2base, 5, 2, true);
show ("dd28", 1, @dec2base, 5, 2, {1});
show ("dd30", 1, @dec2base, 5, 2, single (4));
show ("dd31", 1, @dec2base, 5, "é");
show ("dd32", 1, @dec2base, 5, 2, int8 (5));
