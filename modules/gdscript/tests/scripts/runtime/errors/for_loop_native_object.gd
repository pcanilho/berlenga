func subtest_no_script():
	print("SUBTEST_NO_SCRIPT")
	var resource := Resource.new()
	for i in resource:
		print(i)

func test():
	subtest_no_script()
