% do_string_escapes, undo_string_escapes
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
show ("dse1", 1, @do_string_escapes, 'a\nb\tc\\d\"e\''f\a\b\f\r\v');
show ("dse oct", 1, @do_string_escapes, '\101\60x\7z\1234\0');
show ("dse hex", 1, @do_string_escapes, '\x41\x4a4\x4\xgg');
show ("dse unk", 1, @do_string_escapes, 'a\qb\zc');
show ("dse trail", 1, @do_string_escapes, 'abc\');
show ("dse empty", 1, @do_string_escapes, '');
show ("dse dq empty", 1, @do_string_escapes, "");
show ("dse num", 1, @do_string_escapes, 5);
show ("dse cell", 1, @do_string_escapes, {'a\n'});
show ("dse mat", 1, @do_string_escapes, ['a\n';'b\t']);
show ("dse none", 1, @do_string_escapes);
show ("dse 2", 1, @do_string_escapes, 'a', 'b');
show ("dse dq", 1, @do_string_escapes, "a\\nb");
show ("dse nl", 1, @do_string_escapes, "a\\\nb");
show ("dse 400", 1, @do_string_escapes, '\400\777\8');
show ("dse xx", 1, @do_string_escapes, '\x');
show ("dse X", 1, @do_string_escapes, '\X41');
show ("dse 1x0", 1, @do_string_escapes, char (zeros (1, 0)));
show ("dse 0x3", 1, @do_string_escapes, char (zeros (0, 3)));
show ("dse u", 1, @do_string_escapes, 'é\n');
show ("dse col", 1, @do_string_escapes, ['a';'b']);
show ("dse x7", 1, @do_string_escapes, '\x7');
show ("dse ?", 1, @do_string_escapes, 'a\?');
show ("dse nul", 1, @do_string_escapes, "a\0b\\n");
show ("dse e", 1, @do_string_escapes, '\e');
show ("dse o8", 1, @do_string_escapes, '\18');
show ("use1", 1, @undo_string_escapes, "a\nb\tc\\d\"e'f\a\b\f\r\v\0");
show ("use empty", 1, @undo_string_escapes, "");
show ("use emptysq", 1, @undo_string_escapes, '');
show ("use num", 1, @undo_string_escapes, 5);
show ("use mat", 1, @undo_string_escapes, ["a\n";"b\t"]);
show ("use ctl", 1, @undo_string_escapes, char ([1 2 27 127 200 255]));
show ("use none", 1, @undo_string_escapes);
show ("use cell", 1, @undo_string_escapes, {"a"});
show ("use sq", 1, @undo_string_escapes, 'a\n');
show ("use 1x0", 1, @undo_string_escapes, char (zeros (1, 0)));
show ("use 0x3", 1, @undo_string_escapes, char (zeros (0, 3)));
show ("use 2", 1, @undo_string_escapes, "a", "b");
show ("use col", 1, @undo_string_escapes, ["a";"b"]);
show ("use true", 1, @undo_string_escapes, true);
