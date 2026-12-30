% Ranges and diagonal matrices inside brackets, deblank and blanks at the edges,
% and how an object with its own disp shows inside a struct or a cell.
1;
x = 0:0.5:2
x = [0:0.5:2]
y = {0:0.5:2, [0:0.5:2]}
x = eye (2)
x = [eye(2)]
disp (eye (2));
disp ("end");
fdisp (stdout, eye (2));
disp ("end");
disp (@sin);
x = @sin
x = deblank ("   "); disp (size (x));
x = deblank ({"  ", "a "}); disp (size (x{1})); disp (size (x{2}));
x = deblank (["  ";"  "]); disp (size (x));
x = deblank (["a  ";"bc "]); disp (size (x));
try, blanks (1.5), catch e, disp (e.message), end
printf ("[%s]\n", blanks (3));
q = containers.Map ("a", 1);
s.map = q
c = {q}
z = evalc ("q"); printf ("%s", z);
% output capture: nested, repeated with shorter text, left by an error
function bad ()
  printf ("before ");
  error ("oops");
end
s1 = evalc ("printf ('a%d', 1); s2 = evalc ('disp ([1 2;3 4])'); printf ('b');");
printf ("[%s][%s]\n", s1, s2);
for k = 1:3
  t = evalc ("printf ('%s', repmat ('x', 1, 4-k));");
  printf ("%d ", numel (t));
end
printf ("\n");
try
  t = evalc ("bad ()");
catch e
  disp (e.message);
end
printf ("%d\n", numel (evalc ("1;")));
printf ("<%s>\n", disp ([1.5 2]));
