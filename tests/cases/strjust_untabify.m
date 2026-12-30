% strjust, untabify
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
a = ['a  ';' bb';'c c';'   '];
for m = {"left", "right", "center", "Right", "foo", 5}
show ("strjust", 1, @strjust, a, m{1});
end
show ("strjust default", 1, @strjust, a);
show ("strjust []", 1, @strjust, "");
show ("strjust 0x3", 1, @strjust, char (zeros (0, 3)), "right");
show ("strjust row", 1, @strjust, "  ab ", "center");
show ("strjust row2", 1, @strjust, " abc  ", "center");
show ("strjust nul", 1, @strjust, ["a\0\0";"bcd"], "right");
show ("strjust tab", 1, @strjust, ["a\t ";"bcd"], "right");
show ("strjust num", 1, @strjust, 5, "right");
show ("strjust cell", 1, @strjust, {"a "}, "right");
show ("strjust none", 1, @strjust);
show ("strjust 3", 1, @strjust, "a", "left", 1);
show ("strjust nulleft", 1, @strjust, ["\0\0a";"bcd"], "left");
show ("strjust nulc", 1, @strjust, ["a\0\0\0";"bcde"], "center");
show ("strjust 3d", 1, @strjust, repmat ("a ", [1 1 2]), "right");
show ("strjust sq", 1, @strjust, 'a ', "right");
show ("strjust c5", 1, @strjust, ["a    ";"ab   ";"abc  ";"abcd ";"  a  "], "center");
show ("strjust c6", 1, @strjust, ["a     ";"ab    ";"abc   ";"   abc";" ab   "], "center");
show ("strjust nl", 1, @strjust, ["a\n ";"bcd"], "right");
show ("strjust nonchar", 1, @strjust, [97 32], "right");
show ("strjust empty mode", 1, @strjust, "a ", "");
show ("strjust char(0x0)", 1, @strjust, zeros (0, 0));
show ("unt1", 1, @untabify, "\ta\tbc\td");
show ("unt4", 1, @untabify, "\ta\tbc\td", 4);
show ("unt cell", 1, @untabify, {"\ta", "b\tc"}, 4);
show ("unt mat", 1, @untabify, ["\ta";"b\t"]);
show ("unt deb", 1, @untabify, "\ta\t", 8, true);
show ("unt deb0", 1, @untabify, "\ta\t", 8, false);
show ("unt num", 1, @untabify, 5);
show ("unt none", 1, @untabify);
show ("unt empty", 1, @untabify, "");
show ("unt notab", 1, @untabify, "abc ");
show ("unt notab sq", 1, @untabify, 'abc ');
show ("unt 0", 1, @untabify, "a\tb", 0);
show ("unt 1", 1, @untabify, "a\tb", 1);
show ("unt cell num", 1, @untabify, {1});
show ("unt lead", 1, @untabify, "  \ta");
show ("unt long", 1, @untabify, "abcdefgh\tx");
show ("unt cellcol", 1, @untabify, {"\ta"; "abc\td"});
show ("unt mat2", 1, @untabify, ["\tab ";"abc\t"], 4, true);
show ("unt notab deb", 1, @untabify, "abc  ", 8, true);
show ("unt 4args", 1, @untabify, "a", 1, 2, 3);
show ("unt cell mat", 1, @untabify, {["\ta";"bb"], ""});
show ("unt 2.5", 1, @untabify, "a\tb", 2.5);
show ("unt nl", 1, @untabify, "ab\n\tc");
show ("unt cell deb", 1, @untabify, {"\ta\t", "b  "}, 8, true);
show ("unt notab cell", 1, @untabify, {"a", "bc"});
show ("unt str tw", 1, @untabify, "a\tb", "8");
show ("unt 0x0cell", 1, @untabify, {});
show ("unt lead sq", 1, @untabify, ['a' "\t" 'b']);
for p = {"r", "l", "leftx", "LEFT", "rx", "c", "CENTER", "lx"} show (["sj " p{1}], 1, @strjust, "a   ", p{1}); show (["sj2 " p{1}], 1, @strjust, "   a", p{1}); end
show ("sj cell", 1, @strjust, " a", {"left"});
show ("nz", 1, @untabify, "a\tb", 3);
show ("nz2", 1, @untabify, {"a\tb", "c"}, 0);
show ("nz3", 1, @untabify, {"a\tb"; {1}});
show ("nz4", 1, @untabify, "x\t\ty", 4);
show ("nz5", 1, @untabify, ["a\t";"bc"], 4);
show ("nz6", 1, @untabify, "  a  ", 8, 1);
show ("nz7", 1, @untabify, ["ab  ";"c   "], 8, true);
show ("nz8", 1, @untabify, char (zeros (0, 3)));
show ("nz10", 1, @untabify, {}, 4, true);
