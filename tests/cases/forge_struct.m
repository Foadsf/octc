% Forge "struct" package functions (cell2fields, fields2cell, structcat, fieldempty)
pkg load struct
s = cell2fields ({1, 'a'; 2, 'b'}, {'x', 'y'}, 2, struct ());
printf ('%s %d %d %s\n', mat2str (size (s)), s(1).x, s(2).x, s(2).y);
t = cell2fields ({1, 2, 3}, {'p', 'q', 'r'}, 2, struct ());
printf ('%s %d %d\n', mat2str (size (t)), t.p, t.r);
u = cell2fields ({10; 20}, {'a'; 'b'}, 1, struct ());
printf ('%s %d %d\n', mat2str (size (u)), u.a, u.b);
c = fields2cell (struct ('a', {1, 2}, 'b', {'x', 'y'}), {'b', 'a'});
printf ('%s %s %d\n', mat2str (size (c)), c{1, 2}, c{2, 1});
d = fields2cell (struct ('a', 5, 'b', 6), {'a'});
printf ('%s %d\n', mat2str (size (d)), d{1});
try
  fields2cell (struct ('a', 1), {'zz'});
catch e
  disp (e.message);
end
v = structcat (1, struct ('a', 1), struct ('b', 2));
printf ('%s %s %d %d\n', mat2str (size (v)), strjoin (fieldnames (v)', ','), isempty (v(1).b), v(2).b);
w = structcat (2, struct ('a', {1, 2}), struct ('a', 3));
printf ('%s %d\n', mat2str (size (w)), w(3).a);
x = structcat (1, 0, struct ('a', 1), struct ('b', 2));
printf ('%d %d\n', x(1).b, x(2).a);
y = structcat (1);
printf ('%s %d\n', mat2str (size (y)), isstruct (y));
f = fieldempty (struct ('a', {1, [], 'q', {}}), 'a');
printf ('%s %s\n', mat2str (size (f)), mat2str (f));
