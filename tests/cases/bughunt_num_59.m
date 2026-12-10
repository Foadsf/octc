caught = 0;
try
  speye([-1 2]);
catch
  caught = 1;
end
assert(caught == 1);
caught = 0;
try
  speye([2.5 3.9]);
catch
  caught = 1;
end
assert(caught == 1);
assert(nnz(speye(3)) == 3);
assert(nnz(speye(2, 3)) == 2);
disp('ok bughunt_num_59');
