caught = 0;
try
  repelem(1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1);
catch
  caught = 1;
end
assert(caught == 1);
assert(isequal(repelem(1, 2), [1 1]));
disp('ok bughunt_num_65');
