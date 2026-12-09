function n = funcfile_main()
% A function file run as the program: its return value is not displayed
n = helper_count(4);
printf('counted %d\n', n);
end

function k = helper_count(m)
k = 0;
for i = 1:m
  k = k + i;
end
end
