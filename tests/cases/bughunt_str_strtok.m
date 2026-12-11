t = strtok(char([97 0 98]));
assert(numel(t) == 3);
assert(double(t(2)) == 0);
assert(all(double(t) == [97 0 98]));
disp('ok bughunt_str_strtok');
