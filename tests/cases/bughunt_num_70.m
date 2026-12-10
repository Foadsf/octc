caught = 0;
try
  spline([1 1 2], [1 2 3]);
catch
  caught = 1;
end
assert(caught == 1);
pp = spline([1 2 3], [1 4 9]);
assert(isstruct(pp));
disp('ok bughunt_num_70');
