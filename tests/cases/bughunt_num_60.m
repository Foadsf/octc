caught = 0;
try
  sum(sparse([1 2; 3 4]), 'all');
catch
  caught = 1;
end
assert(caught == 1);
caught = 0;
try
  sum(sparse([1 NaN]), 'omitnan');
catch
  caught = 1;
end
assert(caught == 1);
caught = 0;
try
  sum([1 2; 3 4], 'all');
catch
  caught = 1;
end
assert(caught == 1);
assert(isequal(full(sum(sparse([1 2; 3 4]), 2)), [3; 7]));
assert(isequal(full(sum(sparse([1 2; 3 4]))), [4 6]));
disp('ok bughunt_num_60');
