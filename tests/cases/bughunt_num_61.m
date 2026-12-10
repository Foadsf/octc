caught = 0;
try
  reshape(sparse(ones(2, 2)), 4294967296, 4294967296);
catch
  caught = 1;
end
assert(caught == 1);
assert(isequal(size(reshape(sparse(ones(2, 2)), 1, 4)), [1 4]));
disp('ok bughunt_num_61');
