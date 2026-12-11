caught = 0;
try
  S = speye([4611686018427387904 2]);
  r = reshape(S, 2, 4611686018427387904);
catch
  caught = 1;
end
assert(caught == 1);
assert(isequal(size(reshape(sparse(ones(2, 2)), 1, 4)), [1 4]));
disp('ok bughunt_num_61');
