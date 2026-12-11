F = [1 4 9; 16 25 36; 49 64 81];
h = [0 1 3];
caught = 0;
try
  [Fx, Fy] = gradient(F, h);
catch
  caught = 1;
end
assert(caught == 1);
g = gradient([1 2 4 7 11 16], [1 2 4 7 11 16]);
assert(g(2) == 1);
disp('ok bughunt_num_71');
