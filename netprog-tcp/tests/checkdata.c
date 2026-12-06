#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

struct student
{
	int index;
	char name[20];
	long long ID;
	int class;
	double grade;
	char image[1000];
};

struct student list[100];
int num = 0;

void readitem(int i)
{
	char filename[20] = "./data/";
	char filenum[10];
	sprintf(filenum, "%d", i);
	strcat(filename, filenum);
	FILE* fin = fopen(filename, "r");
	char line[10];
	fgets(line, sizeof(line), fin);
	fgets(list[num].name, sizeof(list[num].name), fin);
	int len = strlen(list[num].name);
	list[num].name[--len] = '\0';
	fgets(line, sizeof(line), fin);
	fscanf(fin, "%lld ", &list[num].ID);
	fgets(line, sizeof(line), fin);
	fscanf(fin, "%d ", &list[num].class);
	fgets(line, sizeof(line), fin);
	fscanf(fin, "%lf ", &list[num].grade);
	fgets(line, sizeof(line), fin);
	fgets(list[num].image, sizeof(list[num].image), fin);
	len = strlen(list[num].image);
	list[num].image[--len] = '\0';
	fclose(fin);
	list[num].index = i;
	num++;
}

void printdouble (double d)
{
	unsigned int round = (unsigned int) (d * 10.0 + 0.5);
	unsigned int whole = round / 10;
	unsigned int frac = round % 10;
	if (frac == 0)
		printf("%u", whole);
	else
		printf("%u.%u", whole, frac);
	printf("\n");
}

void printitem(int i, int j)
{
	printf("%d\n", list[i].index);
	printf("%s\n", list[i].name);
	printf("%lld\n", list[i].ID);
	printf("%d\n", list[i].class);
	printdouble(list[i].grade);
	printf("%c%c\n", list[i].image[3 * j], list[i].image[3 * j + 1]);
}

int main()
{
	srand(time(0));
	bool ifread[100];
	memset(ifread, 0, sizeof(ifread));
	int times1 = rand() % 3 + 5;
	for (int i = 0; i < times1; i++)
	{
		int ran = rand() % 101;
		if (ran != 100)
		{
			printf("%d ", ran);
			ifread[ran] = 1;
		}
	}
	printf("\n");
	int times2 = rand() % 3 + 5;
	for (int i = 0; i < times2; i++)
	{
		int ran = rand() % 101;
		if (ran != 100)
		{
			printf("%d ", ran);
			ifread[ran] = 1;
		}
	}
	printf("\n");
	for (int i = 0; i < 100; i++)
		if (ifread[i]) readitem(i);
	double order_grade[num];
	int order_index[num];
	for (int i = 0; i < num; i++)
	{
		order_grade[i] = list[i].grade;
		order_index[i] = i;
	}
	for (int i = 0; i + 1 < num; i++)
		for (int j = i + 1; j < num; j++)
			if (order_grade[i] > order_grade[j])
			{
				double temp_g = order_grade[i];
				order_grade[i] = order_grade[j];
				order_grade[j] = temp_g;
				int temp_i = order_index[i];
				order_index[i] = order_index[j];
				order_index[j] = temp_i;
			}
	int order = rand() % 7 + 4;
	int byte = rand() % 101;
	printf("%d %d\n\n", order, byte);
	printitem(order_index[order], byte);
	return 0;
}
