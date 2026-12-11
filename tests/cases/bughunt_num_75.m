caught = 0;
try
  diag(sparse(eye(3)), 1.5);
catch
  caught = 1;
end
assert(caught == 1);
caught = 0;
try
  triu(sparse(ones(3)), 0.5);
catch
  caught = 1;
end
assert(caught == 1);
caught = 0;
try
  tril(sparse(ones(3)), 0.5);
catch
  caught = 1;
end
assert(caught == 1);
assert(isequal(full(diag(sparse(eye(3)), 1)), [0; 0]));
disp('ok bughunt_num_75');
