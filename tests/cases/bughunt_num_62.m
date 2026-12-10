caught = 0;
try
  nth_element([3 1 2; 6 4 5], 1, 100);
catch
  caught = 1;
end
assert(caught == 1);
assert(nth_element([3 1 2], 2) == 2);
disp('ok bughunt_num_62');
