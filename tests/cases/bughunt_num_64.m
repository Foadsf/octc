caught = 0;
try
  quantile([1 2 3 4], 0.5, 100);
catch
  caught = 1;
end
assert(caught == 1);
assert(quantile([1 2 3 4], 0.5) == 2.5);
disp('ok bughunt_num_64');
