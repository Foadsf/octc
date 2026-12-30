% every capture starts empty and holds its own text only, whatever the one before it left
n = [];
for k = [9000 10 10 5000 1 0 70000 3]
  s = evalc ('printf ("%s", repmat (char (97 + mod (k, 26)), 1, k))');
  n(end+1) = numel (s);
  assert (all (s == char (97 + mod (k, 26))));
end
disp (n)
% the same length with other text
for k = 1:3
  s = evalc ('printf ("%d%d%d", k, k, k)');
  printf ("[%s]", s);
end
printf ("\n");
% one capture inside another, long then short
for k = [6000 2]
  s = evalc ('printf ("a"); t = evalc (''printf ("%s", repmat ("t", 1, k))''); printf ("b")');
  printf ("%s %d %d\n", s, numel (t), all (t == 't'));
end
% after an error inside a capture
try
  s = evalc ('printf ("lost text"); error ("stop here")');
catch e
  disp (e.message)
end
s = evalc ('printf ("next")');
printf ("[%s]\n", s);
% the text of disp, longer and shorter
a = disp (1:30); b = disp (7); c = disp ('xy');
printf ("%d %d %d [%s][%s]\n", numel (a) > 60, numel (b), numel (c), b, c);
