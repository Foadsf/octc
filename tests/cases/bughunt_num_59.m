assert(isequal(size(speye([-1 2])), [0 2]));
assert(nnz(speye([-1 2])) == 0);
assert(isequal(size(speye(-1, 2)), [0 2]));
caught = 0;
try
  speye([2.5 3]);
catch
  caught = 1;
end
assert(caught == 1);
caught = 0;
try
  speye({2, 2});
catch
  caught = 1;
end
assert(caught == 1);
assert(nnz(speye(3)) == 3);
assert(nnz(speye(2, 3)) == 2);
disp('ok bughunt_num_59');
