x = [3 1 2; 6 4 5];
assert(isequal(nth_element(x, 1, 100), x));
assert(nth_element([3 1 2], 2) == 2);
caught = 0;
try
  nth_element(x, 2, 100);
catch
  caught = 1;
end
assert(caught == 1);
disp('ok bughunt_num_62');
