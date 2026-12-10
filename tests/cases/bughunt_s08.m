1;
% bughunt_s08 - clear with a glob pattern matches the whole name (S8)
ax = 1; axb = 2; bx = 3; ac = 4;
clear *x
disp(exist("ax", "var"))
disp(exist("axb", "var"))
disp(exist("bx", "var"))
disp(exist("ac", "var"))
clear a?b
disp(exist("axb", "var"))
disp(exist("ac", "var"))
