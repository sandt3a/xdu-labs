#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

void writefile(int i1, int i2, int file, int mode)
{
	char inputname[20];
	char outputname[20];
	sprintf(inputname, "./data/%d", file);
	sprintf(outputname, "%c%c", 'A' + i1, 'A' + i2);
	FILE* fin = fopen(inputname, "r");
	FILE* fout = fopen(outputname, "a");
	char send, recv;
	char data[10];
	for (int n = 1; n <= 20; n++)
	{
		fscanf(fin, " %c %c %s", &send, &recv , data);
		if (mode == 0)
			if ((send == 'A' + i1) && (recv == 'A' + i2))
				fprintf(fout, "%c:%s\n", send, data);
		if (mode == 1)
			if ((send == 'A' + i2) && (recv == 'A' + i1))
				fprintf(fout, "%c:%s\n", send, data);
	}
	fclose(fin);
	fclose(fout);
}

int a[6] = {0, 1, 2, 3, 4, 5};

void random_shuffle()
{
	for (int i = 5; i > 0; i--)
	{
		int j = rand() % (i + 1);
		int temp = a[i];
		a[i] = a[j];
		a[j] = temp;
	}
	for (int k = 0; k < 3; k++)
	{
		int lo = 2 * k;
		int hi = 2 * k + 1;
		int ilo = -1;
		int ihi = -1;
		for (int i = 0; i < 6; i++)
		{
			if (a[i] == lo) ilo = i;
			if (a[i] == hi) ihi = i;
		}
		if (ilo > ihi)
		{
			int temp = a[ilo];
			a[ilo] = a[ihi];
			a[ihi] = temp;
		}
	}
	for (int i = 0; i < 6; i++)
		printf("%d ", a[i]);
	printf("\n");
}

int main()
{
	srand(time(0));
	random_shuffle();
	int filenum[3];
	for (int i = 0; i < 3; i++)
		filenum[i] = rand() % 10;
	for (int i = 0; i < 6; i++)
	{
		if (a[i] == 0) printf("A login %d\n", filenum[0]);
		if (a[i] == 1) printf("A logout\n");
		if (a[i] == 2) printf("B login %d\n", filenum[1]);
		if (a[i] == 3) printf("B logout\n");
		if (a[i] == 4) printf("C login %d\n", filenum[2]);
		if (a[i] == 5) printf("C logout\n");
	}
	int open[3] = {-1, -1, -1};
	int opennum = 0;
	bool isopen[3] = {0, 0, 0};
	bool isclose[3] = {0, 0, 0};
	for (int i = 0; i < 6; i++)
	{
		int i1 = a[i] / 2;
		if (a[i] % 2 == 1)
		{
			isclose[i1] = 1;
			continue;
		}
		for (int j = 0; j < opennum; j++)
			writefile(i1, open[j], filenum[open[j]], 1);
		for (int j = 0; j < 3; j++)
		{
			if (i1 != j)
			{
				writefile(i1, j, filenum[i1], 0);
				if ((isopen[j] == 1) && (isclose[j] == 0))
					writefile(j, i1, filenum[i1], 1);
			}
		}
		isopen[i1] = 1;
		open[opennum] = i1;
		opennum++;
	}
	/*printf("A login 0\n");
	writefile(0, 1, 0, 0);
	writefile(0, 2, 0, 0);
	printf("A logout\n");
	printf("B login 0\n");
	writefile(1, 0, 0, 1);
	writefile(1, 0, 0, 0);
	writefile(1, 2, 0, 0);
	printf("C login 0\n");
	writefile(2, 0, 0, 1);
	writefile(2, 1, 0, 1);
	writefile(2, 0, 0, 0);
	writefile(2, 1, 0, 0);
	writefile(1, 2, 0, 1);
	printf("B logout\n");
	printf("C logout\n");*/
	return 0;
}
